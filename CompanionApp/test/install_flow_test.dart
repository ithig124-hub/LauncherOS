import 'dart:async';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:http/http.dart' as http;
import 'package:sqflite_common_ffi/sqflite_ffi.dart';

import 'package:dualcore_connect/data/device_transport.dart';
import 'package:dualcore_connect/data/install_service.dart';
import 'package:dualcore_connect/data/local_database.dart';
import 'package:dualcore_connect/data/simulated_watch_transport.dart';
import 'package:dualcore_connect/models/activity_record.dart';
import 'package:dualcore_connect/models/catalog_entry.dart';
import 'package:dualcore_connect/models/install_job.dart';

import 'test_helpers.dart';

CatalogueEntry _entry(String id) {
  final raw = (loadCleanCatalogue()['entries'] as List)
      .firstWhere((e) => e['id'] == id) as Map;
  return CatalogueEntry.fromJson(
    Map<String, dynamic>.from(raw),
    baseUrl: 'http://localhost:8787',
  );
}

InstallJob _initialJob(CatalogueEntry entry) {
  final now = DateTime.now();
  return InstallJob(
    id: 'req-test-${now.microsecondsSinceEpoch}',
    osId: entry.id,
    name: entry.name,
    version: entry.version,
    state: InstallState.queued,
    bytesTotal: entry.sizeBytes,
    bytesDone: 0,
    progress: 0,
    error: null,
    artifactPath: null,
    createdAt: now,
    updatedAt: now,
  );
}

void main() {
  setUpAll(initTestDatabase);

  test('install verifies, transfers, and commits on the watch', () async {
    final temp = await Directory.systemTemp.createTemp('dc_install_test_');
    addTearDown(() => temp.delete(recursive: true));
    final verifier = loadTestVerifier();
    final transport = SimulatedWatchTransport();
    final service = InstallService(
      client: catalogueClient(loadCleanCatalogue()),
      verifier: verifier,
      transport: transport,
      tempDirectoryProvider: () async => temp,
    );
    final entry = _entry('astroos');
    final device = await transport.getDeviceInfo();
    final states = <InstallState>[];

    final result = await service.start(
      initial: _initialJob(entry),
      entry: entry,
      device: device,
      onUpdate: (job) => states.add(job.state),
    );

    expect(result.state, InstallState.installed);
    expect(states, contains(InstallState.downloading));
    expect(states, contains(InstallState.verifying));
    expect(states, contains(InstallState.transferring));
    expect(states, contains(InstallState.watchVerifying));
    expect(states.last, InstallState.installed);

    final inventory = await transport.getInventory();
    expect(
        inventory
            .any((item) => item.osId == 'astroos' && item.version == '1.2.0'),
        isTrue);
    expect(await transport.getPendingInstalls(), isEmpty);
    final leftovers = temp
        .listSync(recursive: true)
        .where((f) => f.path.contains('dualcore_connect'));
    expect(leftovers, isEmpty);
  });

  test('bad SHA-256 rejects the download and leaves inventory unchanged',
      () async {
    final temp = await Directory.systemTemp.createTemp('dc_bad_hash_test_');
    addTearDown(() => temp.delete(recursive: true));
    final verifier = loadTestVerifier();
    final transport = SimulatedWatchTransport();
    final service = InstallService(
      client: catalogueClient(loadCleanCatalogue(), corruptArtifact: true),
      verifier: verifier,
      transport: transport,
      tempDirectoryProvider: () async => temp,
    );
    final entry = _entry('astroos');
    final device = await transport.getDeviceInfo();

    final result = await service.start(
      initial: _initialJob(entry),
      entry: entry,
      device: device,
      onUpdate: (_) {},
    );

    expect(result.state, InstallState.failed);
    expect(result.error, contains('SHA-256'));
    final inventory = await transport.getInventory();
    expect(inventory.any((item) => item.osId == 'astroos'), isFalse);
    expect(await transport.getPendingInstalls(), isEmpty);
  });

  test('cancel before commit stops the transfer and leaves no package',
      () async {
    final temp = await Directory.systemTemp.createTemp('dc_cancel_test_');
    addTearDown(() => temp.delete(recursive: true));
    final entry = _entry('astroos');
    final client = _SlowClient(entry);
    final transport = SimulatedWatchTransport();
    final service = InstallService(
      client: client,
      verifier: loadTestVerifier(),
      transport: transport,
      tempDirectoryProvider: () async => temp,
    );
    final job = _initialJob(entry);
    final device = await transport.getDeviceInfo();
    final states = <InstallState>[];

    final pending = service.start(
      initial: job,
      entry: entry,
      device: device,
      onUpdate: (update) => states.add(update.state),
    );
    await client.firstChunkSent.future;
    service.cancel(job.id);
    client.finish.complete();
    final result = await pending;

    expect(result.state, InstallState.cancelled);
    expect(states, isNot(contains(InstallState.transferring)));
    expect(states, isNot(contains(InstallState.installed)));
    expect((await transport.getInventory()).any((i) => i.osId == 'astroos'),
        isFalse);
    expect(await transport.getPendingInstalls(), isEmpty);
    final leftovers = temp
        .listSync(recursive: true)
        .where((f) => f.path.contains('dualcore_connect'));
    expect(leftovers, isEmpty);
  });

  test('protected systems are refused and optional systems can be removed',
      () async {
    final transport = SimulatedWatchTransport();
    expect(
      () => transport.removeOs('launcheros'),
      throwsA(isA<StateError>()),
    );

    final entry = _entry('astroos');
    final bytes = mockArtifactBytes(entry.id, entry.version, entry.sizeBytes);
    await transport.stagePackage(
      requestId: 'req-protected-test',
      entry: entry,
      bytes: bytes,
    );
    final pending = await transport.getPendingInstalls();
    expect(pending.single.state.name, 'downloaded');
    expect(
        pending.single.stagingPath, '/WATCH/staging/req-protected-test.part');

    final result = await transport.commitInstall('req-protected-test');
    expect(result.success, isTrue);
    await transport.removeOs('astroos');
    expect((await transport.getInventory()).any((i) => i.osId == 'astroos'),
        isFalse);
  });

  test('activity record keeps UUID, laps and Strava upload state in SQLite',
      () async {
    final db = await LocalDatabase.open(path: inMemoryDatabasePath);
    addTearDown(db.close);
    final session = SportSession(
      id: '11111111-2222-4333-8444-555555555555',
      deviceId: 'dc-v1-sim-001',
      schemaVersion: 1,
      sport: 'run',
      startUtc: DateTime.utc(2026, 12, 20, 6),
      durationSeconds: 1800,
      distanceMeters: null,
      distanceSource: 'none',
      notes: 'No-login manual save',
      laps: [
        SportLap(
          index: 1,
          durationSeconds: 300,
          distanceMeters: null,
          startedAt: DateTime.utc(2026, 12, 20, 6),
        ),
      ],
      uploadState: StravaUploadState.queued,
    );
    await db.saveSession(session);

    final loaded = await db.loadSessions('dc-v1-sim-001');
    expect(loaded.single.id, '11111111-2222-4333-8444-555555555555');
    expect(loaded.single.laps.single.durationSeconds, 300);
    expect(loaded.single.uploadState, StravaUploadState.queued);
    expect(loaded.single.distanceMeters, isNull);
  });

  test('watch capabilities expose LauncherOS mapping', () async {
    final DeviceTransport transport = SimulatedWatchTransport();
    final caps = await transport.getCapabilities();
    final device = await transport.getDeviceInfo();
    expect(caps.launcherMappingVersion, 1);
    expect(device.launcherPresent, isTrue);
    expect(device.profile, 'dc-v1');
  });
}

class _SlowClient extends http.BaseClient {
  _SlowClient(this.entry);
  final CatalogueEntry entry;
  final firstChunkSent = Completer<void>();
  final finish = Completer<void>();

  @override
  Future<http.StreamedResponse> send(http.BaseRequest request) async {
    final bytes = mockArtifactBytes(entry.id, entry.version, entry.sizeBytes);
    final controller = StreamController<List<int>>();
    unawaited(() async {
      controller.add(bytes.sublist(0, 16));
      firstChunkSent.complete();
      await finish.future;
      await controller.close();
    }());
    return http.StreamedResponse(
      controller.stream,
      200,
      contentLength: bytes.length,
      headers: {'content-type': 'application/octet-stream'},
    );
  }
}
