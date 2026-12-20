/// Upload state is stored now. The Strava client that changes it arrives in
/// phase 3. Keeping the enum in the model means records and UI do not need a
/// schema change later.
enum StravaUploadState {
  notLinked,
  notQueued,
  queued,
  uploading,
  uploaded,
  failed
}

extension StravaUploadStateX on StravaUploadState {
  String get label {
    switch (this) {
      case StravaUploadState.notLinked:
        return 'Strava not linked';
      case StravaUploadState.notQueued:
        return 'Not queued';
      case StravaUploadState.queued:
        return 'Queued for Strava';
      case StravaUploadState.uploading:
        return 'Uploading to Strava';
      case StravaUploadState.uploaded:
        return 'Uploaded to Strava';
      case StravaUploadState.failed:
        return 'Upload failed';
    }
  }
}

class SportLap {
  SportLap({
    required this.index,
    required this.durationSeconds,
    required this.distanceMeters,
    required this.startedAt,
  });

  final int index;
  final int durationSeconds;
  final double? distanceMeters;
  final DateTime? startedAt;

  Map<String, Object?> toMap() => {
        'index': index,
        'duration_seconds': durationSeconds,
        'distance_m': distanceMeters,
        'started_at': startedAt?.toUtc().toIso8601String(),
      };

  factory SportLap.fromMap(Map<String, Object?> map) => SportLap(
        index: (map['index'] as num?)?.toInt() ?? 0,
        durationSeconds: (map['duration_seconds'] as num?)?.toInt() ?? 0,
        distanceMeters: (map['distance_m'] as num?)?.toDouble(),
        startedAt: map['started_at'] == null
            ? null
            : DateTime.tryParse(map['started_at'].toString()),
      );
}

/// Version 1 activity record shared by SportOS and future modules.
///
/// Null distance or GPS means the watch did not measure it. The app must not
/// invent those values.
class SportSession {
  SportSession({
    required this.id,
    required this.deviceId,
    required this.schemaVersion,
    required this.sport,
    required this.startUtc,
    required this.durationSeconds,
    required this.distanceMeters,
    required this.distanceSource,
    required this.notes,
    required this.laps,
    required this.uploadState,
    this.stravaUploadId,
    this.stravaActivityId,
  });

  final String id;
  final String deviceId;
  final int schemaVersion;
  final String sport;
  final DateTime startUtc;
  final int durationSeconds;
  final double? distanceMeters;
  final String distanceSource;
  final String notes;
  final List<SportLap> laps;
  final StravaUploadState uploadState;
  final String? stravaUploadId;
  final String? stravaActivityId;

  SportSession copyWith({
    StravaUploadState? uploadState,
    String? stravaUploadId,
    String? stravaActivityId,
  }) {
    return SportSession(
      id: id,
      deviceId: deviceId,
      schemaVersion: schemaVersion,
      sport: sport,
      startUtc: startUtc,
      durationSeconds: durationSeconds,
      distanceMeters: distanceMeters,
      distanceSource: distanceSource,
      notes: notes,
      laps: laps,
      uploadState: uploadState ?? this.uploadState,
      stravaUploadId: stravaUploadId ?? this.stravaUploadId,
      stravaActivityId: stravaActivityId ?? this.stravaActivityId,
    );
  }

  Map<String, Object?> toJson() => {
        'schema_version': schemaVersion,
        'session_id': id,
        'device_id': deviceId,
        'sport': sport,
        'start_utc': startUtc.toUtc().toIso8601String(),
        'duration_seconds': durationSeconds,
        'distance_m': distanceMeters,
        'distance_source': distanceSource,
        'notes': notes,
        'laps': laps.map((l) => l.toMap()).toList(growable: false),
      };

  factory SportSession.fromJson(
    Map<String, Object?> json, {
    String deviceIdFallback = 'dc-v1-001',
  }) {
    final lapsRaw = json['laps'] as List? ?? const [];
    return SportSession(
      id: (json['session_id'] ?? '').toString(),
      deviceId: (json['device_id'] ?? deviceIdFallback).toString(),
      schemaVersion: (json['schema_version'] as num?)?.toInt() ?? 1,
      sport: (json['sport'] ?? 'custom').toString(),
      startUtc: DateTime.parse(
              (json['start_utc'] ?? '1970-01-01T00:00:00Z').toString())
          .toUtc(),
      durationSeconds: (json['duration_seconds'] as num?)?.toInt() ?? 0,
      distanceMeters: (json['distance_m'] as num?)?.toDouble(),
      distanceSource: (json['distance_source'] ?? 'none').toString(),
      notes: (json['notes'] ?? '').toString(),
      laps: lapsRaw
          .whereType<Map>()
          .map((e) => SportLap.fromMap(Map<String, Object?>.from(e)))
          .toList(growable: false),
      uploadState: StravaUploadState.notQueued,
    );
  }

  Map<String, Object?> toDbMap() => {
        ...toJson(),
        'upload_state': uploadState.name,
        'strava_upload_id': stravaUploadId,
        'strava_activity_id': stravaActivityId,
      };

  factory SportSession.fromDbMap(Map<String, Object?> map) {
    // LocalDatabase stores the id column as `id` and puts the assembled laps
    // list in map['laps'].
    final normalized = Map<String, Object?>.from(map);
    normalized['session_id'] ??= map['id'];
    final session = SportSession.fromJson(normalized);
    final uploadName =
        (map['upload_state'] ?? StravaUploadState.notQueued.name).toString();
    return SportSession(
      id: session.id,
      deviceId: session.deviceId,
      schemaVersion: session.schemaVersion,
      sport: session.sport,
      startUtc: session.startUtc,
      durationSeconds: session.durationSeconds,
      distanceMeters: session.distanceMeters,
      distanceSource: session.distanceSource,
      notes: session.notes,
      laps: session.laps,
      uploadState: StravaUploadState.values.firstWhere(
        (e) => e.name == uploadName,
        orElse: () => StravaUploadState.notQueued,
      ),
      stravaUploadId: map['strava_upload_id']?.toString(),
      stravaActivityId: map['strava_activity_id']?.toString(),
    );
  }
}

/// One SportOS daily stats log. The watch writes one log per local day and
/// can deliver it through SportOS or through LauncherOS. `logId` is stable,
/// so the same log can arrive twice without creating a duplicate.
class DailyStatsLog {
  DailyStatsLog({
    required this.schemaVersion,
    required this.logId,
    required this.deviceId,
    required this.source,
    required this.day,
    required this.updatedAt,
    required this.steps,
    required this.stepGoal,
    this.weekDistanceKm,
    this.weekGoalKm,
    this.xp = 0,
    this.level = 1,
    this.streak = 0,
  });

  final int schemaVersion;
  final String logId;
  final String deviceId;
  final String source;
  final String day;
  final DateTime updatedAt;
  final int steps;
  final int stepGoal;
  final double? weekDistanceKm;
  final int? weekGoalKm;
  final int xp;
  final int level;
  final int streak;

  static final RegExp _dayPattern = RegExp(r'^\d{4}-\d{2}-\d{2}$');

  DailyStatsLog copyWith({String? deviceId}) => DailyStatsLog(
        schemaVersion: schemaVersion,
        logId: logId,
        deviceId: deviceId ?? this.deviceId,
        source: source,
        day: day,
        updatedAt: updatedAt,
        steps: steps,
        stepGoal: stepGoal,
        weekDistanceKm: weekDistanceKm,
        weekGoalKm: weekGoalKm,
        xp: xp,
        level: level,
        streak: streak,
      );

  Map<String, Object?> toJson() => {
        'schema_version': schemaVersion,
        'log_id': logId,
        'device_id': deviceId,
        'source': source,
        'day': day,
        'updated_at': updatedAt.toUtc().toIso8601String(),
        'steps': steps,
        'step_goal': stepGoal,
        'week_distance_km': weekDistanceKm,
        'week_goal_km': weekGoalKm,
        'xp': xp,
        'level': level,
        'streak': streak,
      };

  factory DailyStatsLog.fromJson(
    Map<String, Object?> json, {
    String deviceIdFallback = 'dc-v1',
  }) {
    final schema = (json['schema_version'] as num?)?.toInt();
    if (schema != 1) {
      throw const FormatException('Unsupported daily stats schema.');
    }
    final logId = (json['log_id'] ?? '').toString().trim();
    if (logId.isEmpty || logId.length > 64) {
      throw const FormatException('Daily stats log_id is missing.');
    }
    final source = (json['source'] ?? 'sportos').toString().trim();
    if (source.isEmpty) {
      throw const FormatException('Daily stats source is missing.');
    }
    final day = (json['day'] ?? '').toString();
    if (!_dayPattern.hasMatch(day)) {
      throw const FormatException('Daily stats day must be YYYY-MM-DD.');
    }
    final updatedRaw = (json['updated_at'] ?? '').toString();
    final updatedAt = DateTime.tryParse(updatedRaw);
    if (updatedAt == null) {
      throw const FormatException('Daily stats updated_at is invalid.');
    }
    final steps = (json['steps'] as num?)?.toInt();
    if (steps == null || steps < 0) {
      throw const FormatException('Daily stats steps are invalid.');
    }
    final stepGoal = (json['step_goal'] as num?)?.toInt() ?? 0;
    if (stepGoal < 0) {
      throw const FormatException('Daily stats step_goal is invalid.');
    }
    final weekDistance = (json['week_distance_km'] as num?)?.toDouble();
    if (weekDistance != null && (!weekDistance.isFinite || weekDistance < 0)) {
      throw const FormatException('Daily stats week_distance_km is invalid.');
    }
    return DailyStatsLog(
      schemaVersion: schema!,
      logId: logId,
      deviceId: (json['device_id'] ?? deviceIdFallback).toString(),
      source: source,
      day: day,
      updatedAt: updatedAt.toUtc(),
      steps: steps,
      stepGoal: stepGoal,
      weekDistanceKm: weekDistance,
      weekGoalKm: (json['week_goal_km'] as num?)?.toInt(),
      xp: (json['xp'] as num?)?.toInt() ?? 0,
      level: (json['level'] as num?)?.toInt() ?? 1,
      streak: (json['streak'] as num?)?.toInt() ?? 0,
    );
  }
}

const Set<String> protectedOsIds = {
  'launcheros',
  'launcher',
  'boot',
  'recovery',
  'dualboot',
  'splash',
  'bootloader',
  'srmodels',
};
