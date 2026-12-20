import 'dart:async';
import 'dart:io';
import 'dart:typed_data';

import 'package:http/http.dart' as http;
import 'package:path/path.dart' as p;

import '../models/activity_record.dart';
import '../models/catalog_entry.dart';
import '../models/device_models.dart';
import '../models/install_job.dart';
import '../security/package_verifier.dart';
import 'device_transport.dart';

class InstallService {
  InstallService({
    required http.Client client,
    required PackageVerifier verifier,
    required DeviceTransport transport,
    required Future<Directory> Function() tempDirectoryProvider,
  })  : _client = client,
        _verifier = verifier,
        _transport = transport,
        _tempDirectoryProvider = tempDirectoryProvider;

  final http.Client _client;
  final PackageVerifier _verifier;
  final DeviceTransport _transport;
  final Future<Directory> Function() _tempDirectoryProvider;
  final Map<String, bool> _cancelRequests = {};

  void cancel(String requestId) {
    _cancelRequests[requestId] = true;
  }

  Future<InstallJob> start({
    required InstallJob initial,
    required CatalogueEntry entry,
    required DeviceInfo device,
    required void Function(InstallJob job) onUpdate,
  }) async {
    var job = initial.copyWith(
      state: InstallState.validating,
      progress: 0,
      error: null,
      updatedAt: DateTime.now(),
    );
    onUpdate(job);
    File? tempFile;
    Directory? workDir;

    void checkCancel() {
      if (_cancelRequests[job.id] == true) {
        throw const _InstallCancelled();
      }
    }

    try {
      if (!await _verifier.verifyRawEntry(entry.raw)) {
        throw const _InstallFailure('Release metadata signature is not valid.');
      }
      if (!entry.isCompatible(device.profile)) {
        throw _InstallFailure(
            '${entry.name} is not compatible with ${device.model}.');
      }
      if (_compareVersions(device.launcherVersion, entry.minLauncher) < 0) {
        throw _InstallFailure(
          'LauncherOS ${entry.minLauncher} or newer is required.',
        );
      }
      if (!RegExp(r'^[0-9a-f]{64}$').hasMatch(entry.sha256)) {
        throw const _InstallFailure(
            'The package hash is missing or malformed.');
      }
      if (entry.sizeBytes <= 0) {
        throw const _InstallFailure('The package size is not valid.');
      }
      if (!_safeArtifactName(entry.artifactName)) {
        throw const _InstallFailure('The artifact name is not safe.');
      }
      if (protectedOsIds.contains(entry.id) || entry.id == 'launcheros') {
        throw const _InstallFailure(
            'LauncherOS and recovery systems are protected.');
      }
      if (device.batteryPercent < 20) {
        throw const _InstallFailure('Charge the watch to at least 20% first.');
      }
      if (device.storageFreeBytes < entry.sizeBytes + 262144) {
        throw const _InstallFailure(
            'There is not enough free space on the watch.');
      }
      checkCancel();

      job = job.copyWith(
        state: InstallState.downloading,
        bytesTotal: entry.sizeBytes,
        bytesDone: 0,
        progress: 0,
        updatedAt: DateTime.now(),
      );
      onUpdate(job);

      final tempRoot = await _tempDirectoryProvider();
      workDir = Directory(p.join(tempRoot.path, 'dualcore_connect'));
      await workDir.create(recursive: true);
      tempFile = File(p.join(workDir.path, '${job.id}.part'));

      final request = http.Request('GET', Uri.parse(entry.downloadUrl));
      final response =
          await _client.send(request).timeout(const Duration(seconds: 30));
      if (response.statusCode != 200) {
        throw _InstallFailure(
            'Download failed with status ${response.statusCode}.');
      }

      final sink = tempFile.openWrite();
      var done = 0;
      try {
        await for (final chunk in response.stream) {
          checkCancel();
          sink.add(chunk);
          done += chunk.length;
          final fraction = (done / entry.sizeBytes).clamp(0.0, 1.0).toDouble();
          job = job.copyWith(
            bytesDone: done,
            progress: fraction * 0.55,
            updatedAt: DateTime.now(),
          );
          onUpdate(job);
        }
      } finally {
        await sink.close();
      }
      checkCancel();

      job = job.copyWith(
        state: InstallState.verifying,
        progress: 0.62,
        updatedAt: DateTime.now(),
      );
      onUpdate(job);

      final bytes = await tempFile.readAsBytes();
      if (bytes.length != entry.sizeBytes) {
        throw _InstallFailure(
          'Downloaded size is ${bytes.length} bytes, expected ${entry.sizeBytes}.',
        );
      }
      final actualHash = sha256Hex(bytes);
      if (actualHash != entry.sha256) {
        throw const _InstallFailure(
            'SHA-256 check failed. The download was rejected.');
      }
      checkCancel();

      job = job.copyWith(
        state: InstallState.transferring,
        progress: 0.7,
        updatedAt: DateTime.now(),
      );
      onUpdate(job);

      await _transport.stagePackage(
        requestId: job.id,
        entry: entry,
        bytes: Uint8List.fromList(bytes),
      );
      checkCancel();

      job = job.copyWith(
        state: InstallState.watchVerifying,
        progress: 0.9,
        updatedAt: DateTime.now(),
      );
      onUpdate(job);

      final result = await _transport.commitInstall(job.id);
      if (!result.success) {
        throw _InstallFailure(
            result.error ?? 'The watch rejected the package.');
      }

      await _deleteQuietly(tempFile);
      tempFile = null;
      job = job.copyWith(
        state: InstallState.installed,
        bytesDone: entry.sizeBytes,
        progress: 1,
        updatedAt: DateTime.now(),
      );
      onUpdate(job);
      return job;
    } on _InstallCancelled {
      if (tempFile != null) await _deleteQuietly(tempFile);
      await _transport.cancelInstall(job.id);
      job = job.copyWith(
        state: InstallState.cancelled,
        error: 'Cancelled before commit.',
        updatedAt: DateTime.now(),
      );
      onUpdate(job);
      return job;
    } on _InstallFailure catch (e) {
      if (tempFile != null) await _deleteQuietly(tempFile);
      job = job.copyWith(
        state: InstallState.failed,
        error: e.message,
        updatedAt: DateTime.now(),
      );
      onUpdate(job);
      return job;
    } catch (e) {
      if (tempFile != null) await _deleteQuietly(tempFile);
      final cancelled = _cancelRequests[job.id] == true;
      job = job.copyWith(
        state: cancelled ? InstallState.cancelled : InstallState.failed,
        error: cancelled
            ? 'Cancelled before commit.'
            : 'Install failed. Check the watch connection and try again.',
        updatedAt: DateTime.now(),
      );
      onUpdate(job);
      return job;
    } finally {
      await _deleteDirQuietly(workDir);
      _cancelRequests.remove(job.id);
    }
  }

  Future<void> _deleteDirQuietly(Directory? dir) async {
    if (dir == null) return;
    try {
      if (await dir.exists() && dir.listSync().isEmpty) await dir.delete();
    } catch (_) {
      // Temporary cleanup never changes the install result.
    }
  }

  Future<void> _deleteQuietly(File? file) async {
    if (file == null) return;
    try {
      if (await file.exists()) await file.delete();
    } catch (_) {
      // Temporary cleanup never changes the install result.
    }
  }

  bool _safeArtifactName(String name) {
    if (name.length < 5 || name.length > 48) return false;
    final lower = name.toLowerCase();
    if (!lower.endsWith('.bin')) return false;
    if (name.startsWith('.') || name.contains('..')) return false;
    if (!RegExp(r'^[A-Za-z0-9_.-]+$').hasMatch(name)) return false;
    final stem = lower.substring(0, lower.length - 4);
    return !protectedOsIds.contains(stem);
  }

  int _compareVersions(String a, String b) {
    List<int> parts(String v) => v
        .split('.')
        .map((e) => int.tryParse(e.replaceAll(RegExp(r'[^0-9]'), '')) ?? 0)
        .toList();
    final left = parts(a);
    final right = parts(b);
    final count = left.length > right.length ? left.length : right.length;
    for (var i = 0; i < count; i++) {
      final l = i < left.length ? left[i] : 0;
      final r = i < right.length ? right[i] : 0;
      if (l != r) return l.compareTo(r);
    }
    return 0;
  }
}

class _InstallFailure implements Exception {
  const _InstallFailure(this.message);
  final String message;
}

class _InstallCancelled implements Exception {
  const _InstallCancelled();
}
