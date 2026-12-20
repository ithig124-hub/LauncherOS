import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';

import '../models/activity_record.dart';
import '../models/catalog_entry.dart';
import '../models/device_models.dart';
import '../models/install_job.dart';
import 'catalogue_repository.dart';
import 'device_transport.dart';
import 'install_service.dart';
import 'local_database.dart';

class AppState extends ChangeNotifier {
  AppState({
    required this.database,
    required this.catalogue,
    required this.transport,
    required this.installs,
  });

  final LocalDatabase database;
  final CatalogueRepository catalogue;
  final DeviceTransport transport;
  final InstallService installs;

  List<CatalogueEntry> library = [];
  DeviceInfo? device;
  List<InstalledOs> inventory = [];
  List<PendingInstall> pending = [];
  List<InstallJob> jobs = [];
  List<SportSession> sessions = [];
  List<DailyStatsLog> dailyLogs = [];

  String themeId = 'core';
  String profileName = 'Local user';
  bool notificationsEnabled = true;
  bool autoCheckUpdates = true;
  bool wifiOnlyTransfers = true;

  bool refreshing = false;
  bool offline = false;
  DateTime? catalogueFetchedAt;
  String? catalogueWarning;
  final List<String> diagnostics = [];

  String get baseUrl => catalogue.baseUrl;

  Future<void> init() async {
    themeId = await database.getPreference('theme_id') ?? 'core';
    profileName = await database.getPreference('profile_name') ?? 'Local user';
    notificationsEnabled =
        (await database.getPreference('notifications')) != 'false';
    autoCheckUpdates =
        (await database.getPreference('auto_check_updates')) != 'false';
    wifiOnlyTransfers = (await database.getPreference('wifi_only')) != 'false';

    final cached = await catalogue.loadCached();
    if (cached != null) {
      library = cached.entries;
      catalogueFetchedAt = cached.fetchedAt;
      offline = true;
      catalogueWarning = cached.warning;
    }

    await _loadDevice();
    await database.savePairedDevice(
      deviceId: device!.deviceId,
      name: device!.name,
      profile: device!.profile,
    );

    jobs = (await database.loadJobs()).map((job) {
      if (!job.state.isActive) return job;
      return job.copyWith(
        state: InstallState.interrupted,
        error: 'The app closed before the install finished.',
        updatedAt: DateTime.now(),
      );
    }).toList(growable: true);
    for (final job in jobs) {
      await database.saveJob(job);
    }

    sessions = await database.loadSessions(device!.deviceId);
    dailyLogs = await database.loadDailyStatsLogs(device!.deviceId);
    await syncWatchLogs();
    _addDiagnostic('App opened with saved local state.');
    notifyListeners();
    await refreshLibrary();
  }

  Future<void> _loadDevice() async {
    device = await transport.getDeviceInfo();
    inventory = await transport.getInventory();
    pending = await transport.getPendingInstalls();
    await database.replaceInventory(device!.deviceId, inventory);
  }

  Future<void> refreshLibrary() async {
    if (refreshing) return;
    refreshing = true;
    notifyListeners();
    try {
      final result = await catalogue.refresh();
      library = result.entries;
      offline = false;
      catalogueFetchedAt = result.fetchedAt;
      catalogueWarning = result.warning;
      _addDiagnostic(
        result.fromCache
            ? 'Catalogue is unchanged (HTTP 304).'
            : 'Catalogue refreshed with ${result.entries.length} approved entries.',
      );
    } on CatalogueException catch (e) {
      offline = true;
      catalogueWarning = 'Offline. Showing the last validated catalogue.';
      _addDiagnostic('Catalogue refresh failed: ${e.message}');
      if (library.isEmpty) {
        final cached = await catalogue.loadCached();
        if (cached != null) {
          library = cached.entries;
          catalogueFetchedAt = cached.fetchedAt;
        }
      }
    } catch (_) {
      offline = true;
      catalogueWarning = 'Offline. Showing the last validated catalogue.';
      _addDiagnostic('Catalogue refresh failed.');
    } finally {
      refreshing = false;
      notifyListeners();
    }
    await syncWatchLogs();
  }

  /// Pulls SportOS daily stats logs from the watch outbox. Safe to call when
  /// the watch has no logs or delivers the same log more than once.
  Future<void> syncWatchLogs() async {
    try {
      final incoming = await transport.getDailyStatsLogs();
      await acceptDailyStatsLogs(incoming);
    } catch (_) {
      _addDiagnostic('SportOS daily stats sync failed.');
      notifyListeners();
    }
  }

  /// Accepts one or more daily logs. Storage is keyed by log_id, so the same
  /// log twice, or from SportOS then LauncherOS, makes one stored entry.
  Future<void> acceptDailyStatsLogs(List<DailyStatsLog> logs) async {
    if (logs.isEmpty) return;
    final devId = device?.deviceId ?? logs.first.deviceId;
    final normalized = logs
        .map((log) => log.copyWith(deviceId: devId))
        .toList(growable: false);
    await database.saveDailyStatsLogs(normalized);
    dailyLogs = await database.loadDailyStatsLogs(devId);
    _addDiagnostic(
      'SportOS daily stats: ${normalized.length} delivered, ${dailyLogs.length} stored.',
    );
    notifyListeners();
  }

  CatalogueEntry? entryFor(String osId) {
    for (final entry in library) {
      if (entry.id == osId) return entry;
    }
    return null;
  }

  InstalledOs? installedFor(String osId) {
    for (final item in inventory) {
      if (item.osId == osId) return item;
    }
    return null;
  }

  bool updateAvailable(CatalogueEntry entry) {
    final installed = installedFor(entry.id);
    if (installed == null) return false;
    return _compareVersions(entry.version, installed.version) > 0;
  }

  List<CatalogueEntry> get availableUpdates =>
      library.where(updateAvailable).toList(growable: false);

  List<InstallJob> get activeJobs =>
      jobs.where((j) => j.state.isActive).toList(growable: false);

  InstallJob? latestJobFor(String osId) {
    for (final job in jobs) {
      if (job.osId == osId) return job;
    }
    return null;
  }

  Future<void> startInstall(CatalogueEntry entry) async {
    var dev = device;
    if (dev == null) return;
    if (dev.activeOsId != 'launcheros') {
      await transport.requestLauncherForInstall();
      await _loadDevice();
      dev = device;
      _addDiagnostic('Switched the simulated watch to LauncherOS for install.');
    }
    if (dev == null) return;

    final now = DateTime.now();
    final requestId = 'req-${now.microsecondsSinceEpoch}';
    final job = InstallJob(
      id: requestId,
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
    jobs.insert(0, job);
    await database.saveJob(job);
    notifyListeners();

    unawaited(
      installs.start(
        initial: job,
        entry: entry,
        device: dev,
        onUpdate: _onJobUpdate,
      ),
    );
  }

  void _onJobUpdate(InstallJob updated) {
    final index = jobs.indexWhere((j) => j.id == updated.id);
    if (index >= 0) {
      jobs[index] = updated;
    } else {
      jobs.insert(0, updated);
    }
    unawaited(database.saveJob(updated));
    if (!updated.state.isActive) {
      unawaited(_refreshAfterJob(updated));
    }
    notifyListeners();
  }

  Future<void> _refreshAfterJob(InstallJob job) async {
    await _loadDevice();
    if (job.state == InstallState.installed) {
      _addDiagnostic(
          '${job.name} ${job.version} installed and confirmed by the watch.');
    } else if (job.state == InstallState.failed) {
      _addDiagnostic('${job.name} failed: ${job.error ?? 'unknown error'}');
    }
    notifyListeners();
  }

  void cancelJob(String id) {
    installs.cancel(id);
  }

  Future<void> retryJob(InstallJob job) async {
    final entry = entryFor(job.osId);
    if (entry == null) return;
    await startInstall(entry);
  }

  Future<void> launchOs(String osId) async {
    await transport.launchOs(osId);
    await _loadDevice();
    await syncWatchLogs();
    _addDiagnostic(
        'Launched ${device?.activeOsName ?? osId} on the simulated watch.');
    notifyListeners();
  }

  Future<void> removeOs(String osId) async {
    await transport.removeOs(osId);
    await _loadDevice();
    _addDiagnostic('Removed $osId from the simulated watch.');
    notifyListeners();
  }

  Future<void> reconnect() async {
    await transport.reconnect();
    await _loadDevice();
    await syncWatchLogs();
    _addDiagnostic('Reconnected to the simulated watch.');
    notifyListeners();
  }

  Future<void> setTheme(String id) async {
    themeId = id;
    await database.setPreference('theme_id', id);
    notifyListeners();
  }

  Future<void> setProfileName(String name) async {
    final trimmed = name.trim();
    if (trimmed.isEmpty) return;
    profileName = trimmed;
    await database.setPreference('profile_name', trimmed);
    notifyListeners();
  }

  Future<void> setNotifications(bool value) async {
    notificationsEnabled = value;
    await database.setPreference('notifications', value ? 'true' : 'false');
    notifyListeners();
  }

  Future<void> setAutoCheckUpdates(bool value) async {
    autoCheckUpdates = value;
    await database.setPreference(
        'auto_check_updates', value ? 'true' : 'false');
    notifyListeners();
  }

  Future<void> setWifiOnly(bool value) async {
    wifiOnlyTransfers = value;
    await database.setPreference('wifi_only', value ? 'true' : 'false');
    notifyListeners();
  }

  void _addDiagnostic(String line) {
    final stamp = DateTime.now().toUtc().toIso8601String().substring(11, 19);
    diagnostics.insert(0, '[$stamp] $line');
    if (diagnostics.length > 30) {
      diagnostics.removeRange(30, diagnostics.length);
    }
  }

  Future<String> exportData() async {
    final sessionJson = sessions.map((s) => s.toJson()).toList(growable: false);
    final payload = {
      'schema_version': 1,
      'exported_at': DateTime.now().toUtc().toIso8601String(),
      'profile': {'display_name': profileName, 'theme': themeId},
      'device': device?.name,
      'inventory': inventory
          .map((e) => {
                'os_id': e.osId,
                'name': e.name,
                'version': e.version,
              })
          .toList(growable: false),
      'sessions': sessionJson,
      'daily_stats_logs':
          dailyLogs.map((log) => log.toJson()).toList(growable: false),
    };
    return const JsonEncoder.withIndent('  ').convert(payload);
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
