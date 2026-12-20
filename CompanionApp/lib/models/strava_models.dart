import 'activity_record.dart';

/// OAuth tokens for one user on one phone. They are stored only in the
/// phone's secure storage and are never sent to the watch.
class StravaTokens {
  StravaTokens({
    required this.accessToken,
    required this.refreshToken,
    required this.expiresAt,
    this.athleteId,
  });

  final String accessToken;
  final String refreshToken;
  final DateTime expiresAt;
  final String? athleteId;

  bool get needsRefresh =>
      DateTime.now().toUtc().isAfter(expiresAt.toUtc().subtract(const Duration(seconds: 60)));

  Map<String, Object?> toJson() => {
        'access_token': accessToken,
        'refresh_token': refreshToken,
        'expires_at': expiresAt.toUtc().millisecondsSinceEpoch ~/ 1000,
        'athlete_id': athleteId,
      };

  factory StravaTokens.fromJson(Map<String, Object?> json) {
    final access = (json['access_token'] ?? '').toString().trim();
    final refresh = (json['refresh_token'] ?? '').toString().trim();
    if (access.isEmpty) {
      throw const FormatException('Strava response has no access token.');
    }
    final expiresRaw = json['expires_at'];
    DateTime? expiresAt;
    if (expiresRaw is num) {
      expiresAt = DateTime.fromMillisecondsSinceEpoch(
        (expiresRaw * 1000).round(),
        isUtc: true,
      );
    } else if (expiresRaw != null) {
      expiresAt = DateTime.tryParse(expiresRaw.toString())?.toUtc();
    }
    if (expiresAt == null) {
      throw const FormatException('Strava response has no token expiry.');
    }
    final athleteRaw = json['athlete'];
    String? athleteId;
    if (athleteRaw is Map) {
      final id = athleteRaw['id'];
      if (id != null) athleteId = id.toString();
    } else if (json['athlete_id'] != null) {
      athleteId = json['athlete_id'].toString();
    }
    return StravaTokens(
      accessToken: access,
      refreshToken: refresh,
      expiresAt: expiresAt,
      athleteId: athleteId,
    );
  }
}

/// One finished SportOS session announced by the watch in
/// /WATCH/Sync/strava/<log_id>.json. The watch stores only this metadata and
/// the CSV path; it never stores a Strava token or password.
class WatchWorkoutUpload {
  WatchWorkoutUpload({
    required this.schemaVersion,
    required this.logId,
    required this.dailyLogId,
    required this.csvPath,
    required this.sport,
    required this.startUtc,
    required this.durationSeconds,
    required this.state,
    required this.updatedAt,
    this.stravaActivityId,
  });

  final int schemaVersion;

  /// Stable session log id. It is the upload dedupe key and Strava external_id.
  final String logId;

  /// The SportOS daily stats log for the session day.
  final String dailyLogId;
  final String csvPath;
  final String sport;
  final DateTime startUtc;
  final int durationSeconds;

  /// ready, queued, uploading, uploaded or failed.
  final String state;
  final DateTime updatedAt;
  final String? stravaActivityId;

  static const Set<String> allowedStates = {
    'ready',
    'queued',
    'uploading',
    'uploaded',
    'failed',
  };

  WatchWorkoutUpload copyWith({
    String? state,
    String? stravaActivityId,
    DateTime? updatedAt,
  }) =>
      WatchWorkoutUpload(
        schemaVersion: schemaVersion,
        logId: logId,
        dailyLogId: dailyLogId,
        csvPath: csvPath,
        sport: sport,
        startUtc: startUtc,
        durationSeconds: durationSeconds,
        state: state ?? this.state,
        updatedAt: updatedAt ?? this.updatedAt,
        stravaActivityId: stravaActivityId ?? this.stravaActivityId,
      );

  Map<String, Object?> toJson() => {
        'schema_version': schemaVersion,
        'log_id': logId,
        'daily_log_id': dailyLogId,
        'csv_path': csvPath,
        'sport': sport,
        'start_utc': startUtc.toUtc().toIso8601String(),
        'duration_seconds': durationSeconds,
        'state': state,
        'updated_at': updatedAt.toUtc().toIso8601String(),
        'strava_activity_id': stravaActivityId,
      };

  factory WatchWorkoutUpload.fromJson(
    Map<String, Object?> json, {
    String? fallbackLogId,
  }) {
    final schema = (json['schema_version'] as num?)?.toInt();
    if (schema != 1) {
      throw const FormatException('Unsupported workout upload schema.');
    }
    final logId = (json['log_id'] ?? fallbackLogId ?? '').toString().trim();
    if (logId.isEmpty || logId.length > 96) {
      throw const FormatException('Workout log_id is missing.');
    }
    final dailyLogId = (json['daily_log_id'] ?? '').toString().trim();
    if (dailyLogId.isEmpty) {
      throw const FormatException('Workout daily_log_id is missing.');
    }
    final csvPath = (json['csv_path'] ?? '').toString().trim();
    if (!csvPath.startsWith('/WATCH/workouts/') ||
        !csvPath.endsWith('.csv') ||
        csvPath.contains('..')) {
      throw const FormatException('Workout csv_path is not safe.');
    }
    final sport = (json['sport'] ?? '').toString().trim();
    if (sport.isEmpty) {
      throw const FormatException('Workout sport is missing.');
    }
    final startRaw = (json['start_utc'] ?? '').toString().trim();
    final startUtc = DateTime.tryParse(startRaw)?.toUtc();
    if (startUtc == null || startUtc.year < 2000) {
      throw const FormatException('Workout start_utc is invalid.');
    }
    final duration = (json['duration_seconds'] as num?)?.toInt();
    if (duration == null || duration <= 0) {
      throw const FormatException('Workout duration_seconds is invalid.');
    }
    final state = (json['state'] ?? 'ready').toString().trim();
    if (!allowedStates.contains(state)) {
      throw const FormatException('Workout state is invalid.');
    }
    final updatedAt =
        DateTime.tryParse((json['updated_at'] ?? '').toString())?.toUtc() ??
            DateTime.now().toUtc();
    return WatchWorkoutUpload(
      schemaVersion: schema!,
      logId: logId,
      dailyLogId: dailyLogId,
      csvPath: csvPath,
      sport: sport,
      startUtc: startUtc,
      durationSeconds: duration,
      state: state,
      updatedAt: updatedAt,
      stravaActivityId: json['strava_activity_id']?.toString(),
    );
  }
}

StravaUploadState uploadStateForWatch(String watchState) {
  switch (watchState) {
    case 'queued':
      return StravaUploadState.queued;
    case 'uploading':
      return StravaUploadState.uploading;
    case 'uploaded':
      return StravaUploadState.uploaded;
    case 'failed':
      return StravaUploadState.failed;
    default:
      return StravaUploadState.notQueued;
  }
}

String watchStateForUpload(StravaUploadState state) {
  switch (state) {
    case StravaUploadState.queued:
      return 'queued';
    case StravaUploadState.uploading:
      return 'uploading';
    case StravaUploadState.uploaded:
      return 'uploaded';
    case StravaUploadState.failed:
      return 'failed';
    case StravaUploadState.notLinked:
    case StravaUploadState.notQueued:
      return 'ready';
  }
}
