enum InstallState {
  queued,
  validating,
  downloading,
  verifying,
  transferring,
  watchVerifying,
  installed,
  failed,
  cancelled,
  interrupted,
}

extension InstallStateX on InstallState {
  String get label {
    switch (this) {
      case InstallState.queued:
        return 'Queued';
      case InstallState.validating:
        return 'Checking package';
      case InstallState.downloading:
        return 'Downloading';
      case InstallState.verifying:
        return 'Checking SHA-256';
      case InstallState.transferring:
        return 'Transferring to watch';
      case InstallState.watchVerifying:
        return 'Watch checking and committing';
      case InstallState.installed:
        return 'Installed';
      case InstallState.failed:
        return 'Failed';
      case InstallState.cancelled:
        return 'Cancelled';
      case InstallState.interrupted:
        return 'Interrupted';
    }
  }

  bool get isActive =>
      this == InstallState.queued ||
      this == InstallState.validating ||
      this == InstallState.downloading ||
      this == InstallState.verifying ||
      this == InstallState.transferring ||
      this == InstallState.watchVerifying;

  bool get canCancel => isActive && this != InstallState.watchVerifying;
}

class InstallJob {
  InstallJob({
    required this.id,
    required this.osId,
    required this.name,
    required this.version,
    required this.state,
    required this.bytesTotal,
    required this.bytesDone,
    required this.progress,
    required this.error,
    required this.artifactPath,
    required this.createdAt,
    required this.updatedAt,
  });

  final String id;
  final String osId;
  final String name;
  final String version;
  final InstallState state;
  final int bytesTotal;
  final int bytesDone;
  final double progress;
  final String? error;
  final String? artifactPath;
  final DateTime createdAt;
  final DateTime updatedAt;

  InstallJob copyWith({
    InstallState? state,
    int? bytesTotal,
    int? bytesDone,
    double? progress,
    String? error,
    String? artifactPath,
    DateTime? updatedAt,
  }) {
    return InstallJob(
      id: id,
      osId: osId,
      name: name,
      version: version,
      state: state ?? this.state,
      bytesTotal: bytesTotal ?? this.bytesTotal,
      bytesDone: bytesDone ?? this.bytesDone,
      progress: progress ?? this.progress,
      error: error ?? this.error,
      artifactPath: artifactPath ?? this.artifactPath,
      createdAt: createdAt,
      updatedAt: updatedAt ?? this.updatedAt,
    );
  }

  Map<String, Object?> toMap() => {
        'id': id,
        'os_id': osId,
        'name': name,
        'version': version,
        'state': state.name,
        'bytes_total': bytesTotal,
        'bytes_done': bytesDone,
        'progress': progress,
        'error': error,
        'artifact_path': artifactPath,
        'created_at': createdAt.millisecondsSinceEpoch,
        'updated_at': updatedAt.millisecondsSinceEpoch,
      };

  factory InstallJob.fromMap(Map<String, Object?> map) {
    final stateName = (map['state'] ?? 'queued').toString();
    return InstallJob(
      id: map['id'].toString(),
      osId: map['os_id'].toString(),
      name: map['name'].toString(),
      version: map['version'].toString(),
      state: InstallState.values.firstWhere(
        (e) => e.name == stateName,
        orElse: () => InstallState.interrupted,
      ),
      bytesTotal: (map['bytes_total'] as num?)?.toInt() ?? 0,
      bytesDone: (map['bytes_done'] as num?)?.toInt() ?? 0,
      progress: (map['progress'] as num?)?.toDouble() ?? 0,
      error: map['error']?.toString(),
      artifactPath: map['artifact_path']?.toString(),
      createdAt: DateTime.fromMillisecondsSinceEpoch(
        (map['created_at'] as num?)?.toInt() ?? 0,
      ),
      updatedAt: DateTime.fromMillisecondsSinceEpoch(
        (map['updated_at'] as num?)?.toInt() ?? 0,
      ),
    );
  }
}
