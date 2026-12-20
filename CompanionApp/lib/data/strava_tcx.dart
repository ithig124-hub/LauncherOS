import '../models/activity_record.dart';
import '../models/strava_models.dart';

class StravaSportMapping {
  StravaSportMapping(this.stravaActivityType, this.tcxSport);
  final String stravaActivityType;
  final String tcxSport;
}

/// Maps SportOS sport names to Strava upload activity_type and TCX Sport.
StravaSportMapping mapSportOSSport(String sport) {
  final key = sport.trim().toUpperCase();
  switch (key) {
    case 'RUN':
    case 'ATHLETICS TRACK':
      return StravaSportMapping('Run', 'Running');
    case 'WALK':
      return StravaSportMapping('Walk', 'Walking');
    case 'XC':
      return StravaSportMapping('TrailRun', 'Running');
    case 'CYCLE':
      return StravaSportMapping('Ride', 'Biking');
    case 'HIIT':
      return StravaSportMapping('Workout', 'Other');
    case 'STRENGTH':
      return StravaSportMapping('WeightTraining', 'Other');
    case 'YOGA / MOBILITY':
      return StravaSportMapping('Yoga', 'Other');
    case 'ROWING':
      return StravaSportMapping('Rowing', 'Other');
    case 'HIKING':
      return StravaSportMapping('Hike', 'Other');
    default:
      // Manual-score sports have duration and scores only. Upload them as a
      // generic workout; never invent distance, GPS or heart rate.
      return StravaSportMapping('Workout', 'Other');
  }
}

class ParsedWorkoutLap {
  ParsedWorkoutLap({
    required this.durationSeconds,
    required this.distanceMeters,
  });
  final double durationSeconds;
  final double? distanceMeters;
}

class ParsedWorkoutCsv {
  ParsedWorkoutCsv({
    required this.sport,
    required this.durationSeconds,
    required this.distanceMeters,
    required this.distanceSource,
    required this.laps,
  });

  final String sport;
  final int durationSeconds;
  final double? distanceMeters;
  final String distanceSource;
  final List<ParsedWorkoutLap> laps;
}

/// Parses the existing /WATCH/workouts CSV without changing its format.
ParsedWorkoutCsv parseWorkoutCsv(String csvText) {
  if (csvText.trim().isEmpty) {
    throw const FormatException('The workout CSV is empty.');
  }
  final lines = csvText.replaceAll('\r\n', '\n').split('\n');
  final fields = <String, String>{};
  var inLaps = false;
  var sawLapHeader = false;
  final laps = <ParsedWorkoutLap>[];

  for (final raw in lines) {
    final line = raw.trim();
    if (line.isEmpty) continue;
    if (line.startsWith('#')) {
      if (line.toLowerCase().contains('laps')) inLaps = true;
      continue;
    }
    if (inLaps) {
      if (line.startsWith('idx,')) {
        sawLapHeader = true;
        continue;
      }
      if (sawLapHeader && RegExp(r'^\d+,').hasMatch(line)) {
        final parts = line.split(',');
        if (parts.length >= 5) {
          final idx = int.tryParse(parts[0].trim());
          final km = double.tryParse(parts[1].trim());
          final sec = double.tryParse(parts[2].trim());
          final ms = int.tryParse(parts[4].trim());
          if (idx == null || km == null || sec == null) {
            throw const FormatException('A workout lap row is invalid.');
          }
          final duration = (ms != null && ms > 0) ? ms / 1000.0 : sec;
          if (duration > 0) {
            laps.add(ParsedWorkoutLap(
              durationSeconds: duration,
              distanceMeters: km > 0 ? km * 1000.0 : null,
            ));
          }
        }
        continue;
      }
    }
    final comma = line.indexOf(',');
    if (comma <= 0) continue;
    fields[line.substring(0, comma).trim()] = line.substring(comma + 1).trim();
  }

  final sport = (fields['sport'] ?? '').trim();
  if (sport.isEmpty) {
    throw const FormatException('The workout CSV has no sport.');
  }
  final duration = int.tryParse((fields['duration_sec'] ?? '').trim());
  if (duration == null || duration <= 0) {
    throw const FormatException('The workout CSV has no valid duration.');
  }
  final distanceKm = double.tryParse((fields['distance_km'] ?? '').trim());
  final source = (fields['distance_source'] ?? 'not measured').trim();
  double? distanceMeters;
  if (distanceKm != null &&
      distanceKm.isFinite &&
      distanceKm > 0 &&
      source.toLowerCase() != 'not measured') {
    distanceMeters = distanceKm * 1000.0;
  }

  final normalizedLaps = <ParsedWorkoutLap>[];
  if (laps.isEmpty) {
    normalizedLaps.add(ParsedWorkoutLap(
      durationSeconds: duration.toDouble(),
      distanceMeters: distanceMeters,
    ));
  } else {
    var total = 0.0;
    for (final lap in laps) {
      total += lap.durationSeconds;
      normalizedLaps.add(ParsedWorkoutLap(
        durationSeconds: lap.durationSeconds,
        distanceMeters: distanceMeters == null ? null : lap.distanceMeters,
      ));
    }
    if (total > duration + 1.0) {
      throw const FormatException('Workout laps are longer than the session.');
    }
    if (total < duration - 1.0) {
      normalizedLaps.add(ParsedWorkoutLap(
        durationSeconds: duration - total,
        distanceMeters: null,
      ));
    }
  }

  return ParsedWorkoutCsv(
    sport: sport,
    durationSeconds: duration,
    distanceMeters: distanceMeters,
    distanceSource: source,
    laps: normalizedLaps,
  );
}

class TcxDocument {
  TcxDocument({
    required this.xml,
    required this.activityType,
    required this.tcxSport,
    required this.name,
    required this.description,
    required this.parsed,
  });
  final String xml;
  final String activityType;
  final String tcxSport;
  final String name;
  final String description;
  final ParsedWorkoutCsv parsed;
}

String _isoUtc(DateTime value) {
  final v = value.toUtc();
  String two(int n) => n.toString().padLeft(2, '0');
  return '${v.year.toString().padLeft(4, '0')}-${two(v.month)}-${two(v.day)}'
      'T${two(v.hour)}:${two(v.minute)}:${two(v.second)}Z';
}

/// Builds TCX from the SportOS sidecar metadata, workout CSV and matching
/// daily stats log. It never adds GPS positions, heart rate or invented
/// distance. A missing measured distance stays absent from the TCX.
TcxDocument buildTcx({
  required WatchWorkoutUpload upload,
  required String csvText,
  required DailyStatsLog dailyLog,
}) {
  if (dailyLog.logId != upload.dailyLogId) {
    throw const FormatException('The daily stats log does not match this session.');
  }
  final parsed = parseWorkoutCsv(csvText);
  final mapping = mapSportOSSport(parsed.sport);
  final start = upload.startUtc.toUtc();
  final name = 'SportOS ${parsed.sport}';

  final buffer = StringBuffer()
    ..writeln('<?xml version="1.0" encoding="UTF-8"?>')
    ..writeln('<TrainingCenterDatabase xmlns="http://www.garmin.com/xmlschemas/TrainingCenterDatabase/v2">')
    ..writeln('  <Activities>')
    ..writeln('    <Activity Sport="${mapping.tcxSport}">')
    ..writeln('      <Id>${_isoUtc(start)}</Id>');

  var lapStart = start;
  var cumulative = 0.0;
  for (final lap in parsed.laps) {
    final lapEnd = lapStart.add(Duration(milliseconds: (lap.durationSeconds * 1000).round()));
    buffer
      ..writeln('      <Lap StartTime="${_isoUtc(lapStart)}">')
      ..writeln('        <TotalTimeSeconds>${lap.durationSeconds.toStringAsFixed(3)}</TotalTimeSeconds>');
    if (lap.distanceMeters != null && lap.distanceMeters! > 0) {
      buffer.writeln('        <DistanceMeters>${lap.distanceMeters!.toStringAsFixed(1)}</DistanceMeters>');
    }
    buffer
      ..writeln('        <Intensity>Active</Intensity>')
      ..writeln('        <TriggerMethod>Manual</TriggerMethod>')
      ..writeln('        <Track>')
      ..writeln('          <Trackpoint>')
      ..writeln('            <Time>${_isoUtc(lapStart)}</Time>')
      ..writeln('          </Trackpoint>')
      ..writeln('          <Trackpoint>')
      ..writeln('            <Time>${_isoUtc(lapEnd)}</Time>')
      ..writeln('          </Trackpoint>')
      ..writeln('        </Track>')
      ..writeln('      </Lap>');
    cumulative += lap.durationSeconds;
    lapStart = lapEnd;
  }

  // Keep duration tied to the CSV total even if the rounded laps differ.
  if ((cumulative - parsed.durationSeconds).abs() > 0.01 && parsed.laps.length == 1) {
    // The single lap already came from the CSV duration.
  }

  buffer
    ..writeln('    </Activity>')
    ..writeln('  </Activities>')
    ..writeln('  <Author>')
    ..writeln('    <Name>DualCore Connect</Name>')
    ..writeln('  </Author>')
    ..writeln('</TrainingCenterDatabase>');

  return TcxDocument(
    xml: buffer.toString(),
    activityType: mapping.stravaActivityType,
    tcxSport: mapping.tcxSport,
    name: name,
    description: 'SportOS session from daily stats log ${dailyLog.logId}',
    parsed: parsed,
  );
}
