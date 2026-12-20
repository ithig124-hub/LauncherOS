import 'dart:typed_data';

import '../models/activity_record.dart';
import '../models/catalog_entry.dart';
import '../models/device_models.dart';
import '../models/strava_models.dart';

/// Shared by the simulated watch and the future BLE/Wi-Fi watch link.
abstract class DeviceTransport {
  Future<DeviceInfo> getDeviceInfo();
  Future<WatchCapabilities> getCapabilities();
  Future<List<InstalledOs>> getInventory();
  Future<List<PendingInstall>> getPendingInstalls();

  /// Reads SportOS daily stats logs from /WATCH/Sync/outbox. The same log may
  /// be returned more than once; the app deduplicates by log_id.
  Future<List<DailyStatsLog>> getDailyStatsLogs();

  /// Reads finished SportOS session sidecars from /WATCH/Sync/strava/.
  Future<List<WatchWorkoutUpload>> getWorkoutUploads();

  /// Reads one existing /WATCH/workouts/ CSV. The watch only exposes that
  /// directory to the app.
  Future<String?> readWorkoutCsv(String csvPath);

  /// Writes the upload state back to the watch sidecar so the SportOS menu
  /// can show it. No token or Strava secret is ever written to the watch.
  Future<void> updateWorkoutUploadState({
    required String logId,
    required String state,
    String? stravaActivityId,
  });

  /// Stage one downloaded package on the watch. When LauncherOS is present the
  /// implementation also writes the request to /WATCH/DualCore/pending.json.
  Future<PendingInstall> stagePackage({
    required String requestId,
    required CatalogueEntry entry,
    required Uint8List bytes,
  });

  /// The watch verifies size and SHA-256 again, moves the package to
  /// /WATCH/bin and records it in inventory.json.
  Future<InstallCommitResult> commitInstall(String requestId);

  Future<void> cancelInstall(String requestId);
  Future<void> requestLauncherForInstall();
  Future<void> launchOs(String osId);
  Future<void> removeOs(String osId);
  Future<void> reconnect();
}
