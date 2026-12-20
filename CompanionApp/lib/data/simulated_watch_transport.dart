import 'dart:typed_data';

import '../models/activity_record.dart';
import '../models/catalog_entry.dart';
import '../models/device_models.dart';
import '../models/strava_models.dart';
import '../security/package_verifier.dart';
import 'device_transport.dart';

/// A transparent mock of the V1 watch. It implements the same handoff that
/// LauncherOS V2 reads from /WATCH/DualCore/pending.json and inventory.json.
/// The UI labels every screen that uses it as simulated.
class SimulatedWatchTransport implements DeviceTransport {
  SimulatedWatchTransport({bool connected = true}) : _connected = connected {
    _seed();
  }

  static const int _totalStorage = 32 * 1024 * 1024 * 1024;
  static const String _deviceId = 'dc-v1-sim-001';

  bool _connected;
  String _activeOsId = 'launcheros';
  String _activeOsName = 'LauncherOS';
  int _battery = 82;
  int _storageFree = 30 * 1024 * 1024 * 1024;
  final int _configRevision = 3;
  DateTime? _lastSync = DateTime.now().subtract(const Duration(minutes: 12));

  final Map<String, InstalledOs> _inventory = {};
  final Map<String, int> _installedSizes = {};
  final List<PendingInstall> _pending = [];
  final Map<String, Uint8List> _staged = {};
  final Map<String, DailyStatsLog> _statsLogs = {};
  final Map<String, WatchWorkoutUpload> _workoutUploads = {};
  final Map<String, String> _workoutCsvs = {};

  void _seed() {
    final bundled = <String, List<Object>>{
      'launcheros': ['LauncherOS', '2.1.0', 1488992],
      'sportos': ['SportOS', '5.4.0', 1508992],
      'noteos': ['NoteOS', '2.1.0', 1411904],
      'bookos': ['BookOS', '1.4.0', 788432],
      'tkdos': ['TKDOS', '3.0.0', 1497008],
      'gameos': ['GameOS', '2.2.0', 1451888],
    };
    var used = 0;
    for (final entry in bundled.entries) {
      final value = entry.value;
      final installed = InstalledOs(
        osId: entry.key,
        name: value[0] as String,
        version: value[1] as String,
        sha256: List.filled(64, '0').join(),
        artifact: '/WATCH/bin/${value[0]}.bin',
        installedAt: '2026-12-01T00:00:00Z',
        requestId: 'factory',
      );
      _inventory[entry.key] = installed;
      _installedSizes[entry.key] = value[2] as int;
      used += value[2] as int;
    }
    _storageFree = _totalStorage - used;
  }

  @override
  Future<DeviceInfo> getDeviceInfo() async {
    return DeviceInfo(
      deviceId: _deviceId,
      name: 'DualCore V1 (simulated)',
      model: 'DualCore V1',
      profile: 'dc-v1',
      batteryPercent: _battery,
      storageTotalBytes: _totalStorage,
      storageFreeBytes: _storageFree,
      activeOsId: _activeOsId,
      activeOsName: _activeOsName,
      firmwareVersion: 'V1.0-sim',
      launcherVersion: '2.1.0',
      connected: _connected,
      simulated: true,
      launcherPresent: true,
      launcherMappingVersion: 1,
      lastSyncUtc: _lastSync,
      wifiNetworks: [
        WifiNetwork(
          ssid: 'HomeNet',
          priority: 1,
          connected: true,
          lastSuccessUtc: _lastSync,
        ),
        WifiNetwork(ssid: 'Studio 2.4', priority: 2, connected: false),
      ],
      configRevision: _configRevision,
    );
  }

  @override
  Future<WatchCapabilities> getCapabilities() async => WatchCapabilities(
        launcherMappingVersion: 1,
        canStage: _connected,
        canLaunch: _connected,
        canRemoveOptional: _connected,
      );

  @override
  Future<List<InstalledOs>> getInventory() async {
    final out = _inventory.values.toList()
      ..sort((a, b) => a.name.toLowerCase().compareTo(b.name.toLowerCase()));
    return out;
  }

  @override
  Future<List<PendingInstall>> getPendingInstalls() async {
    return List<PendingInstall>.unmodifiable(_pending);
  }

  @override
  Future<List<DailyStatsLog>> getDailyStatsLogs() async {
    final out = _statsLogs.values.toList()
      ..sort((a, b) => b.day.compareTo(a.day));
    return List<DailyStatsLog>.unmodifiable(out);
  }

  /// Test helper: simulates the app reading one outbox log. The same log can
  /// be delivered again without making a duplicate.
  void receiveDailyStatsLogForTest(DailyStatsLog log) {
    _statsLogs[log.logId] = log;
  }

  @override
  Future<List<WatchWorkoutUpload>> getWorkoutUploads() async {
    final out = _workoutUploads.values.toList()
      ..sort((a, b) => b.updatedAt.compareTo(a.updatedAt));
    return List<WatchWorkoutUpload>.unmodifiable(out);
  }

  @override
  Future<String?> readWorkoutCsv(String csvPath) async => _workoutCsvs[csvPath];

  @override
  Future<void> updateWorkoutUploadState({
    required String logId,
    required String state,
    String? stravaActivityId,
  }) async {
    final upload = _workoutUploads[logId];
    if (upload == null) return;
    _workoutUploads[logId] = upload.copyWith(
      state: state,
      stravaActivityId: stravaActivityId,
      updatedAt: DateTime.now().toUtc(),
    );
  }

  /// Test helper: simulates one finished SportOS session CSV plus its sidecar.
  void receiveWorkoutUploadForTest({
    required WatchWorkoutUpload upload,
    required String csvText,
  }) {
    _workoutUploads[upload.logId] = upload;
    _workoutCsvs[upload.csvPath] = csvText;
  }

  WatchWorkoutUpload? workoutUploadForTest(String logId) =>
      _workoutUploads[logId];

  @override
  Future<PendingInstall> stagePackage({
    required String requestId,
    required CatalogueEntry entry,
    required Uint8List bytes,
  }) async {
    if (!_connected) {
      throw StateError('The simulated watch is disconnected.');
    }
    _staged[requestId] = Uint8List.fromList(bytes);
    final pending = PendingInstall(
      requestId: requestId,
      osId: entry.id,
      name: entry.name,
      version: entry.version,
      sha256: entry.sha256,
      sizeBytes: entry.sizeBytes,
      artifactName: entry.artifactName,
      state: PendingInstallState.downloaded,
      stagingPath: '/WATCH/staging/$requestId.part',
      updatedAt: DateTime.now().toUtc(),
    );
    _pending.removeWhere((p) => p.requestId == requestId);
    _pending.add(pending);
    return pending;
  }

  @override
  Future<InstallCommitResult> commitInstall(String requestId) async {
    if (!_connected) {
      return InstallCommitResult.fail('The simulated watch is disconnected.');
    }
    final index = _pending.indexWhere((p) => p.requestId == requestId);
    if (index < 0) {
      return InstallCommitResult.fail(
          'Install request was not found on the watch.');
    }
    final pending = _pending[index];
    final bytes = _staged[requestId];
    if (bytes == null) {
      _markFailed(index);
      return InstallCommitResult.fail('Staged package is missing.');
    }
    if (bytes.length != pending.sizeBytes) {
      _markFailed(index);
      return InstallCommitResult.fail('The watch size check failed.');
    }
    if (sha256Hex(bytes) != pending.sha256.toLowerCase()) {
      _markFailed(index);
      return InstallCommitResult.fail('The watch SHA-256 check failed.');
    }
    if (protectedOsIds.contains(pending.osId) || pending.osId == 'launcheros') {
      _markFailed(index);
      return InstallCommitResult.fail(
          'LauncherOS and recovery systems are protected.');
    }
    if (!_validArtifactName(pending.artifactName)) {
      _markFailed(index);
      return InstallCommitResult.fail('Artifact name is not safe.');
    }

    final artifact = '/WATCH/bin/${pending.artifactName}';
    final installed = InstalledOs(
      osId: pending.osId,
      name: pending.name,
      version: pending.version,
      sha256: pending.sha256,
      artifact: artifact,
      installedAt: pending.updatedAt.toUtc().toIso8601String(),
      requestId: pending.requestId,
    );
    _inventory[pending.osId] = installed;
    final oldSize = _installedSizes[pending.osId] ?? 0;
    _installedSizes[pending.osId] = pending.sizeBytes;
    _storageFree =
        (_storageFree + oldSize - pending.sizeBytes).clamp(0, _totalStorage);
    _pending.removeAt(index);
    _staged.remove(requestId);
    _lastSync = DateTime.now();
    return InstallCommitResult.ok();
  }

  void _markFailed(int index) {
    final p = _pending[index];
    _pending[index] = PendingInstall(
      requestId: p.requestId,
      osId: p.osId,
      name: p.name,
      version: p.version,
      sha256: p.sha256,
      sizeBytes: p.sizeBytes,
      artifactName: p.artifactName,
      state: PendingInstallState.failed,
      stagingPath: p.stagingPath,
      updatedAt: DateTime.now().toUtc(),
    );
    _staged.remove(p.requestId);
  }

  bool _validArtifactName(String name) {
    if (name.length < 5 || name.length > 48) return false;
    final lower = name.toLowerCase();
    if (!lower.endsWith('.bin')) return false;
    if (name.startsWith('.') || name.contains('..')) return false;
    if (!RegExp(r'^[A-Za-z0-9_.-]+$').hasMatch(name)) return false;
    final stem = lower.substring(0, lower.length - 4);
    return !protectedOsIds.contains(stem);
  }

  @override
  Future<void> cancelInstall(String requestId) async {
    final index = _pending.indexWhere((p) => p.requestId == requestId);
    if (index >= 0) _pending.removeAt(index);
    _staged.remove(requestId);
  }

  @override
  Future<void> requestLauncherForInstall() async {
    if (!_connected) throw StateError('The simulated watch is disconnected.');
    _activeOsId = 'launcheros';
    _activeOsName = 'LauncherOS';
    _lastSync = DateTime.now();
  }

  @override
  Future<void> launchOs(String osId) async {
    if (!_connected) throw StateError('The simulated watch is disconnected.');
    final target = _inventory[osId];
    if (target == null) throw StateError('OS is not installed.');
    _activeOsId = target.osId;
    _activeOsName = target.name;
    _lastSync = DateTime.now();
  }

  @override
  Future<void> removeOs(String osId) async {
    if (!_connected) throw StateError('The simulated watch is disconnected.');
    if (protectedOsIds.contains(osId)) {
      throw StateError('Protected systems cannot be removed.');
    }
    if (_activeOsId == osId) {
      throw StateError('Launch another OS before removing the active one.');
    }
    _inventory.remove(osId);
    final oldSize = _installedSizes.remove(osId) ?? 0;
    _storageFree = (_storageFree + oldSize).clamp(0, _totalStorage);
    _lastSync = DateTime.now();
  }

  @override
  Future<void> reconnect() async {
    _connected = true;
    _lastSync = DateTime.now();
  }

  // Test helpers.
  void setConnectedForTest(bool value) => _connected = value;
  void setBatteryForTest(int value) => _battery = value.clamp(0, 100);
  void addInstalledForTest(InstalledOs item, int sizeBytes) {
    _inventory[item.osId] = item;
    _installedSizes[item.osId] = sizeBytes;
    _storageFree = (_storageFree - sizeBytes).clamp(0, _totalStorage);
  }
}
