import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';

import '../models/activity_record.dart';
import '../models/catalog_entry.dart';
import '../models/device_models.dart';
import '../models/install_job.dart';
import '../models/strava_models.dart';
import 'catalogue_repository.dart';
import 'device_transport.dart';
import 'install_service.dart';
import 'local_database.dart';
import 'strava_service.dart';
import 'strava_tcx.dart';

class AppState extends ChangeNotifier {
  AppState({
    required this.database,
    required this.catalogue,
    required this.transport,
    required this.installs,
    this.strava,
  });

  final LocalDatabase database;
  final CatalogueRepository catalogue;
  final DeviceTransport transport;
  final InstallService installs;
  final StravaService? strava;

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

  // Strava state. Tokens live in the phone secure store through StravaService.
  StravaTokens? stravaTokens;
  bool stravaLinked = false;
  bool stravaUploadEnabled = false;
  bool stravaWifiOnly = true;
  bool stravaConnecting = false;
  bool stravaProcessing = false;
  String? stravaWarning;
  final Map<String, WatchWorkoutUpload> _watchUploads = {};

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
    stravaUploadEnabled =
        (await database.getPreference('strava_upload_enabled')) == 'true';
    stravaWifiOnly =
        (await database.getPreference('strava_wifi_only')) != 'false';
    if (strava != null) {
      try {
        stravaTokens = await strava!.loadTokens();
        stravaLinked = stravaTokens != null;
      } catch (_) {
        stravaTokens = null;
        stravaLinked = false;
      }
    }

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
    await syncWatchStrava();
    if (stravaUploadEnabled && stravaLinked) {
      unawaited(processStravaQueue());
    }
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

  /// Pulls finished SportOS session announcements from the watch and keeps
  /// one local record per session log_id. Repeats never create a second row.
  Future<void> syncWatchStrava() async {
    if (strava == null) return;
    final devId = device?.deviceId ?? 'dc-v1-sim-001';
    List<WatchWorkoutUpload> uploads;
    try {
      uploads = await transport.getWorkoutUploads();
    } catch (_) {
      _addDiagnostic('SportOS Strava session sync failed.');
      return;
    }
    var changed = false;
    for (final upload in uploads) {
      _watchUploads[upload.logId] = upload;
      final index = sessions.indexWhere((s) => s.id == upload.logId);
      if (index < 0) {
        final session = SportSession(
          id: upload.logId,
          deviceId: devId,
          schemaVersion: 1,
          sport: upload.sport.toLowerCase(),
          startUtc: upload.startUtc,
          durationSeconds: upload.durationSeconds,
          distanceMeters: null,
          distanceSource: 'none',
          notes: '',
          laps: const [],
          uploadState: uploadStateForWatch(upload.state),
          stravaActivityId: upload.stravaActivityId,
        );
        await database.saveSession(session);
        sessions.add(session);
        changed = true;
        continue;
      }
      final existing = sessions[index];
      SportSession? next;
      if (upload.state == 'uploaded' &&
          existing.uploadState != StravaUploadState.uploaded) {
        next = existing.copyWith(
          uploadState: StravaUploadState.uploaded,
          stravaActivityId: upload.stravaActivityId,
        );
      } else if (upload.state == 'queued' &&
          existing.uploadState == StravaUploadState.notQueued) {
        next = existing.copyWith(uploadState: StravaUploadState.queued);
      }
      if (next != null) {
        sessions[index] = next;
        await database.saveSession(next);
        changed = true;
      }
    }
    if (changed) {
      sessions = await database.loadSessions(devId);
      notifyListeners();
    }
  }

  /// Uploads queued sessions only when the user enabled upload and linked
  /// Strava. Wi-Fi only is the default. A failed session waits for retry.
  Future<void> processStravaQueue() async {
    final service = strava;
    if (service == null || !stravaLinked || !stravaUploadEnabled) return;
    if (stravaWifiOnly && !(await service.onWifi())) {
      stravaWarning = 'Waiting for Wi-Fi to upload to Strava.';
      _addDiagnostic('Strava upload waits for Wi-Fi (Wi-Fi only is on).');
      notifyListeners();
      return;
    }
    if (stravaProcessing) return;
    stravaProcessing = true;
    notifyListeners();
    try {
      final pending = sessions
          .where((s) =>
              s.uploadState == StravaUploadState.queued ||
              s.uploadState == StravaUploadState.uploading)
          .map((s) => s.id)
          .toList(growable: false);
      for (final id in pending) {
        final index = sessions.indexWhere((s) => s.id == id);
        if (index < 0) continue;
        final session = sessions[index];
        if (session.uploadState != StravaUploadState.queued &&
            session.uploadState != StravaUploadState.uploading) {
          continue;
        }
        await _uploadSession(session);
      }
    } finally {
      stravaProcessing = false;
      notifyListeners();
    }
  }

  Future<void> _uploadSession(SportSession session) async {
    final service = strava;
    if (service == null) return;
    String? uploadId = session.stravaUploadId;
    stravaWarning = null;
    try {
      var upload = _watchUploads[session.id];
      if (upload == null) {
        await syncWatchStrava();
        upload = _watchUploads[session.id];
      }
      if (upload == null) {
        throw const FormatException('The watch session record is missing.');
      }
      final csvText = await transport.readWorkoutCsv(upload.csvPath);
      if (csvText == null || csvText.trim().isEmpty) {
        throw const FormatException('The workout CSV is empty or missing.');
      }
      DailyStatsLog? dailyLog;
      for (final log in dailyLogs) {
        if (log.logId == upload.dailyLogId) {
          dailyLog = log;
          break;
        }
      }
      if (dailyLog == null) {
        await syncWatchLogs();
        for (final log in dailyLogs) {
          if (log.logId == upload.dailyLogId) {
            dailyLog = log;
            break;
          }
        }
      }
      if (dailyLog == null) {
        throw FormatException(
            'Daily stats log ${upload.dailyLogId} was not found.');
      }
      final tcx = buildTcx(
        upload: upload,
        csvText: csvText,
        dailyLog: dailyLog,
      );

      await _setSessionUploadState(
        session.id,
        StravaUploadState.uploading,
        stravaUploadId: uploadId,
      );
      await _updateWatchUploadState(session.id, 'uploading');

      final result = await service.upload(
        logId: session.id,
        tcx: tcx.xml,
        activityType: tcx.activityType,
        name: tcx.name,
        description: tcx.description,
        existingUploadId: uploadId,
      );
      await _setSessionUploadState(
        session.id,
        StravaUploadState.uploaded,
        stravaUploadId: result.uploadId,
        stravaActivityId: result.activityId,
      );
      await _updateWatchUploadState(
        session.id,
        'uploaded',
        stravaActivityId: result.activityId,
      );
      _addDiagnostic(
          'Strava uploaded ${session.id} as activity ${result.activityId}.');
    } on StravaRefreshException catch (e) {
      await _failStravaSession(session.id, e.message, uploadId: uploadId);
    } on StravaNotLinkedException catch (e) {
      await _failStravaSession(session.id, e.message, uploadId: uploadId);
    } on StravaNetworkException catch (e) {
      await _failStravaSession(session.id, e.message,
          uploadId: e.uploadId ?? uploadId);
    } on StravaUploadException catch (e) {
      await _failStravaSession(session.id, e.message,
          uploadId: e.uploadId ?? uploadId);
    } catch (e) {
      await _failStravaSession(
        session.id,
        e is FormatException ? e.message : 'Strava upload failed: $e',
        uploadId: uploadId,
      );
    }
  }

  Future<void> _failStravaSession(String sessionId, String message,
      {String? uploadId}) async {
    await _setSessionUploadState(
      sessionId,
      StravaUploadState.failed,
      stravaUploadId: uploadId,
    );
    await _updateWatchUploadState(sessionId, 'failed');
    stravaWarning = message;
    _addDiagnostic('Strava upload failed for $sessionId: $message');
  }

  Future<void> _setSessionUploadState(
    String sessionId,
    StravaUploadState state, {
    String? stravaUploadId,
    String? stravaActivityId,
  }) async {
    final index = sessions.indexWhere((s) => s.id == sessionId);
    if (index < 0) return;
    final current = sessions[index];
    final updated = SportSession(
      id: current.id,
      deviceId: current.deviceId,
      schemaVersion: current.schemaVersion,
      sport: current.sport,
      startUtc: current.startUtc,
      durationSeconds: current.durationSeconds,
      distanceMeters: current.distanceMeters,
      distanceSource: current.distanceSource,
      notes: current.notes,
      laps: current.laps,
      uploadState: state,
      stravaUploadId: stravaUploadId ?? current.stravaUploadId,
      stravaActivityId: stravaActivityId ?? current.stravaActivityId,
    );
    sessions[index] = updated;
    await database.saveSession(updated);
    notifyListeners();
  }

  Future<void> _updateWatchUploadState(
    String logId,
    String state, {
    String? stravaActivityId,
  }) async {
    try {
      await transport.updateWorkoutUploadState(
        logId: logId,
        state: state,
        stravaActivityId: stravaActivityId,
      );
      final upload = _watchUploads[logId];
      if (upload != null) {
        _watchUploads[logId] = upload.copyWith(
          state: state,
          stravaActivityId: stravaActivityId,
          updatedAt: DateTime.now().toUtc(),
        );
      }
    } catch (_) {
      _addDiagnostic('Could not write Strava state to the watch.');
    }
  }

  Future<void> retryStravaUpload(String sessionId) async {
    final index = sessions.indexWhere((s) => s.id == sessionId);
    if (index < 0) return;
    if (sessions[index].uploadState == StravaUploadState.uploaded) return;
    await _setSessionUploadState(sessionId, StravaUploadState.queued);
    await _updateWatchUploadState(sessionId, 'queued');
    await processStravaQueue();
  }

  Future<void> retryAllFailedStrava() async {
    for (final session in sessions
        .where((s) => s.uploadState == StravaUploadState.failed)
        .map((s) => s.id)
        .toList(growable: false)) {
      await _setSessionUploadState(session, StravaUploadState.queued);
      await _updateWatchUploadState(session, 'queued');
    }
    await processStravaQueue();
  }

  Future<void> connectStrava() async {
    final service = strava;
    if (service == null) {
      stravaWarning = 'Strava is not configured in this build.';
      notifyListeners();
      return;
    }
    if (stravaConnecting) return;
    stravaConnecting = true;
    stravaWarning = null;
    notifyListeners();
    try {
      final tokens = await service.connect();
      stravaTokens = tokens;
      stravaLinked = true;
      _addDiagnostic('Strava linked on this phone.');
      stravaConnecting = false;
      notifyListeners();
      if (stravaUploadEnabled) await processStravaQueue();
      return;
    } catch (e) {
      stravaWarning = e.toString();
      _addDiagnostic('Strava link failed: $e');
    } finally {
      stravaConnecting = false;
      notifyListeners();
    }
  }

  Future<void> unlinkStrava() async {
    final service = strava;
    if (service == null) return;
    await service.unlink();
    stravaTokens = null;
    stravaLinked = false;
    stravaWarning = null;
    _addDiagnostic('Strava unlinked on this phone. Tokens were cleared.');
    notifyListeners();
  }

  Future<void> setStravaUploadEnabled(bool value) async {
    stravaUploadEnabled = value;
    await database.setPreference(
        'strava_upload_enabled', value ? 'true' : 'false');
    _addDiagnostic(value
        ? 'Strava upload enabled for finished SportOS sessions.'
        : 'Strava upload disabled.');
    notifyListeners();
    if (value) await processStravaQueue();
  }

  Future<void> setStravaWifiOnly(bool value) async {
    stravaWifiOnly = value;
    await database.setPreference('strava_wifi_only', value ? 'true' : 'false');
    notifyListeners();
    if (value) await processStravaQueue();
  }

  List<SportSession> get stravaQueued => sessions
      .where((s) =>
          s.uploadState == StravaUploadState.queued ||
          s.uploadState == StravaUploadState.uploading)
      .toList(growable: false);
  List<SportSession> get stravaUploaded => sessions
      .where((s) => s.uploadState == StravaUploadState.uploaded)
      .toList(growable: false);
  List<SportSession> get stravaFailed => sessions
      .where((s) => s.uploadState == StravaUploadState.failed)
      .toList(growable: false);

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
    await syncWatchStrava();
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
    await syncWatchStrava();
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
      'strava': {
        'linked': stravaLinked,
        'upload_enabled': stravaUploadEnabled,
        'wifi_only': stravaWifiOnly,
        'queued': stravaQueued.length,
        'uploaded': stravaUploaded.length,
        'failed': stravaFailed.length,
      },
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
