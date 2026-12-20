class WifiNetwork {
  WifiNetwork({
    required this.ssid,
    required this.priority,
    required this.connected,
    this.lastSuccessUtc,
  });

  final String ssid;
  final int priority;
  final bool connected;
  final DateTime? lastSuccessUtc;
}

class InstalledOs {
  InstalledOs({
    required this.osId,
    required this.name,
    required this.version,
    required this.sha256,
    required this.artifact,
    required this.installedAt,
    required this.requestId,
  });

  final String osId;
  final String name;
  final String version;
  final String sha256;
  final String artifact;
  final String installedAt;
  final String requestId;

  Map<String, Object?> toDbMap(String deviceId) => {
        'device_id': deviceId,
        'os_id': osId,
        'name': name,
        'version': version,
        'sha256': sha256,
        'artifact': artifact,
        'installed_at': installedAt,
        'request_id': requestId,
      };

  factory InstalledOs.fromDbMap(Map<String, Object?> map) => InstalledOs(
        osId: map['os_id'].toString(),
        name: map['name'].toString(),
        version: map['version'].toString(),
        sha256: map['sha256']?.toString() ?? '',
        artifact: map['artifact']?.toString() ?? '',
        installedAt: map['installed_at']?.toString() ?? '',
        requestId: map['request_id']?.toString() ?? '',
      );
}

enum PendingInstallState { queued, downloaded, committed, failed }

class PendingInstall {
  PendingInstall({
    required this.requestId,
    required this.osId,
    required this.name,
    required this.version,
    required this.sha256,
    required this.sizeBytes,
    required this.artifactName,
    required this.state,
    required this.stagingPath,
    required this.updatedAt,
  });

  final String requestId;
  final String osId;
  final String name;
  final String version;
  final String sha256;
  final int sizeBytes;
  final String artifactName;
  final PendingInstallState state;
  final String stagingPath;
  final DateTime updatedAt;

  Map<String, Object?> toPendingJson() => {
        'request_id': requestId,
        'os_id': osId,
        'name': name,
        'version': version,
        'sha256': sha256,
        'size_bytes': sizeBytes,
        'artifact_name': artifactName,
        'state': state.name,
        'updated_at': updatedAt.toUtc().toIso8601String(),
      };
}

class DeviceInfo {
  DeviceInfo({
    required this.deviceId,
    required this.name,
    required this.model,
    required this.profile,
    required this.batteryPercent,
    required this.storageTotalBytes,
    required this.storageFreeBytes,
    required this.activeOsId,
    required this.activeOsName,
    required this.firmwareVersion,
    required this.launcherVersion,
    required this.connected,
    required this.simulated,
    required this.launcherPresent,
    required this.launcherMappingVersion,
    required this.lastSyncUtc,
    required this.wifiNetworks,
    required this.configRevision,
  });

  final String deviceId;
  final String name;
  final String model;
  final String profile;
  final int batteryPercent;
  final int storageTotalBytes;
  final int storageFreeBytes;
  final String activeOsId;
  final String activeOsName;
  final String firmwareVersion;
  final String launcherVersion;
  final bool connected;
  final bool simulated;
  final bool launcherPresent;
  final int launcherMappingVersion;
  final DateTime? lastSyncUtc;
  final List<WifiNetwork> wifiNetworks;
  final int configRevision;

  int get storageUsedBytes => storageTotalBytes - storageFreeBytes;
}

class WatchCapabilities {
  WatchCapabilities({
    required this.launcherMappingVersion,
    required this.canStage,
    required this.canLaunch,
    required this.canRemoveOptional,
  });

  final int launcherMappingVersion;
  final bool canStage;
  final bool canLaunch;
  final bool canRemoveOptional;
}

class InstallCommitResult {
  InstallCommitResult.ok()
      : success = true,
        error = null;
  InstallCommitResult.fail(this.error) : success = false;

  final bool success;
  final String? error;
}
