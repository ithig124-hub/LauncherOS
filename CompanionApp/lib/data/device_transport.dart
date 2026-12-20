import 'dart:typed_data';

import '../models/catalog_entry.dart';
import '../models/device_models.dart';

/// Shared by the simulated watch and the future BLE/Wi-Fi watch link.
abstract class DeviceTransport {
  Future<DeviceInfo> getDeviceInfo();
  Future<WatchCapabilities> getCapabilities();
  Future<List<InstalledOs>> getInventory();
  Future<List<PendingInstall>> getPendingInstalls();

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
