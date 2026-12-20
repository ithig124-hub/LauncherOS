import 'dart:convert';

import 'package:path/path.dart' as p;
import 'package:sqflite/sqflite.dart';

import '../models/activity_record.dart';
import '../models/device_models.dart';
import '../models/install_job.dart';

class CachedCatalogue {
  CachedCatalogue({
    required this.revision,
    required this.generatedAt,
    required this.etag,
    required this.fetchedAt,
    required this.entries,
  });

  final int revision;
  final String generatedAt;
  final String? etag;
  final DateTime fetchedAt;
  final List<Map<String, dynamic>> entries;
}

class LocalDatabase {
  LocalDatabase._(this._db);

  final Database _db;

  static Future<LocalDatabase> open({String? path}) async {
    final dbPath =
        path ?? p.join(await getDatabasesPath(), 'dualcore_connect.db');
    final db = await openDatabase(
      dbPath,
      version: 2,
      onCreate: (database, version) async {
        await database.execute('''
          CREATE TABLE paired_devices (
            device_id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            profile TEXT NOT NULL,
            paired_at INTEGER NOT NULL
          )
        ''');
        await database.execute('''
          CREATE TABLE device_inventory (
            device_id TEXT NOT NULL,
            os_id TEXT NOT NULL,
            name TEXT NOT NULL,
            version TEXT NOT NULL,
            sha256 TEXT,
            artifact TEXT,
            installed_at TEXT,
            request_id TEXT,
            PRIMARY KEY (device_id, os_id)
          )
        ''');
        await database.execute('''
          CREATE TABLE catalog_entries (
            id TEXT PRIMARY KEY,
            version TEXT NOT NULL,
            raw_json TEXT NOT NULL,
            fetched_at INTEGER NOT NULL
          )
        ''');
        await database.execute('''
          CREATE TABLE catalogue_cache (
            id INTEGER PRIMARY KEY CHECK (id = 1),
            etag TEXT,
            revision INTEGER NOT NULL,
            generated_at TEXT NOT NULL,
            fetched_at INTEGER NOT NULL
          )
        ''');
        await database.execute('''
          CREATE TABLE install_jobs (
            id TEXT PRIMARY KEY,
            os_id TEXT NOT NULL,
            name TEXT NOT NULL,
            version TEXT NOT NULL,
            state TEXT NOT NULL,
            bytes_total INTEGER NOT NULL,
            bytes_done INTEGER NOT NULL,
            progress REAL NOT NULL,
            error TEXT,
            artifact_path TEXT,
            created_at INTEGER NOT NULL,
            updated_at INTEGER NOT NULL
          )
        ''');
        await database.execute('''
          CREATE TABLE sync_cursor (
            device_id TEXT PRIMARY KEY,
            cursor TEXT NOT NULL
          )
        ''');
        await database.execute('''
          CREATE TABLE sport_sessions (
            id TEXT PRIMARY KEY,
            device_id TEXT NOT NULL,
            schema_version INTEGER NOT NULL,
            sport TEXT NOT NULL,
            start_utc TEXT NOT NULL,
            duration_seconds INTEGER NOT NULL,
            distance_m REAL,
            distance_source TEXT NOT NULL,
            notes TEXT,
            upload_state TEXT NOT NULL,
            strava_upload_id TEXT,
            strava_activity_id TEXT,
            created_at INTEGER NOT NULL
          )
        ''');
        await database.execute('''
          CREATE TABLE sport_laps (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            session_id TEXT NOT NULL,
            lap_index INTEGER NOT NULL,
            duration_seconds INTEGER NOT NULL,
            distance_m REAL,
            started_at TEXT,
            UNIQUE (session_id, lap_index)
          )
        ''');
        await database.execute('''
          CREATE TABLE os_settings (
            device_id TEXT NOT NULL,
            os_id TEXT NOT NULL,
            settings_json TEXT NOT NULL,
            updated_at INTEGER NOT NULL,
            PRIMARY KEY (device_id, os_id)
          )
        ''');
        await database.execute('''
          CREATE TABLE user_preferences (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL
          )
        ''');
        await _createDailyStatsTable(database);
      },
      onUpgrade: (database, oldVersion, newVersion) async {
        if (oldVersion < 2) {
          await _createDailyStatsTable(database);
        }
      },
    );
    return LocalDatabase._(db);
  }

  static Future<void> _createDailyStatsTable(DatabaseExecutor db) async {
    await db.execute('''
      CREATE TABLE IF NOT EXISTS daily_stats_logs (
        log_id TEXT PRIMARY KEY,
        device_id TEXT NOT NULL,
        source TEXT NOT NULL,
        day TEXT NOT NULL,
        updated_at TEXT NOT NULL,
        steps INTEGER NOT NULL,
        step_goal INTEGER NOT NULL,
        schema_version INTEGER NOT NULL,
        raw_json TEXT NOT NULL,
        received_at INTEGER NOT NULL
      )
    ''');
    await db.execute(
      'CREATE INDEX IF NOT EXISTS idx_daily_stats_device_day '
      'ON daily_stats_logs (device_id, day)',
    );
  }

  Future<void> close() => _db.close();

  Future<String?> getPreference(String key) async {
    final rows = await _db.query(
      'user_preferences',
      columns: ['value'],
      where: 'key = ?',
      whereArgs: [key],
      limit: 1,
    );
    return rows.isEmpty ? null : rows.first['value']?.toString();
  }

  Future<void> setPreference(String key, String value) async {
    await _db.insert(
      'user_preferences',
      {'key': key, 'value': value},
      conflictAlgorithm: ConflictAlgorithm.replace,
    );
  }

  Future<void> saveCatalogue({
    required int revision,
    required String generatedAt,
    required String? etag,
    required List<Map<String, dynamic>> entries,
    required DateTime fetchedAt,
  }) async {
    await _db.transaction((tx) async {
      await tx.delete('catalog_entries');
      final stamp = fetchedAt.millisecondsSinceEpoch;
      for (final entry in entries) {
        await tx.insert(
          'catalog_entries',
          {
            'id': entry['id'].toString(),
            'version': entry['version'].toString(),
            'raw_json': jsonEncode(entry),
            'fetched_at': stamp,
          },
          conflictAlgorithm: ConflictAlgorithm.replace,
        );
      }
      await tx.insert(
        'catalogue_cache',
        {
          'id': 1,
          'etag': etag,
          'revision': revision,
          'generated_at': generatedAt,
          'fetched_at': stamp,
        },
        conflictAlgorithm: ConflictAlgorithm.replace,
      );
    });
  }

  Future<CachedCatalogue?> loadCatalogueCache() async {
    final metaRows = await _db.query('catalogue_cache', limit: 1);
    if (metaRows.isEmpty) return null;
    final meta = metaRows.first;
    final entryRows = await _db.query('catalog_entries', orderBy: 'id');
    final entries = entryRows
        .map((row) {
          try {
            return Map<String, dynamic>.from(
              jsonDecode(row['raw_json'].toString()) as Map,
            );
          } catch (_) {
            return null;
          }
        })
        .whereType<Map<String, dynamic>>()
        .toList(growable: false);
    return CachedCatalogue(
      revision: (meta['revision'] as num?)?.toInt() ?? 0,
      generatedAt: meta['generated_at']?.toString() ?? '',
      etag: meta['etag']?.toString(),
      fetchedAt: DateTime.fromMillisecondsSinceEpoch(
        (meta['fetched_at'] as num?)?.toInt() ?? 0,
      ),
      entries: entries,
    );
  }

  Future<void> replaceInventory(
      String deviceId, List<InstalledOs> items) async {
    await _db.transaction((tx) async {
      await tx.delete('device_inventory',
          where: 'device_id = ?', whereArgs: [deviceId]);
      for (final item in items) {
        await tx.insert(
          'device_inventory',
          item.toDbMap(deviceId),
          conflictAlgorithm: ConflictAlgorithm.replace,
        );
      }
    });
  }

  Future<List<InstalledOs>> loadInventory(String deviceId) async {
    final rows = await _db.query(
      'device_inventory',
      where: 'device_id = ?',
      whereArgs: [deviceId],
      orderBy: 'name COLLATE NOCASE',
    );
    return rows.map(InstalledOs.fromDbMap).toList(growable: false);
  }

  Future<void> saveJob(InstallJob job) async {
    await _db.insert(
      'install_jobs',
      job.toMap(),
      conflictAlgorithm: ConflictAlgorithm.replace,
    );
  }

  Future<List<InstallJob>> loadJobs() async {
    final rows = await _db.query('install_jobs', orderBy: 'created_at DESC');
    return rows.map(InstallJob.fromMap).toList(growable: false);
  }

  Future<void> saveSession(SportSession session) async {
    await _db.transaction((tx) async {
      await tx.insert(
        'sport_sessions',
        {
          'id': session.id,
          'device_id': session.deviceId,
          'schema_version': session.schemaVersion,
          'sport': session.sport,
          'start_utc': session.startUtc.toUtc().toIso8601String(),
          'duration_seconds': session.durationSeconds,
          'distance_m': session.distanceMeters,
          'distance_source': session.distanceSource,
          'notes': session.notes,
          'upload_state': session.uploadState.name,
          'strava_upload_id': session.stravaUploadId,
          'strava_activity_id': session.stravaActivityId,
          'created_at': DateTime.now().millisecondsSinceEpoch,
        },
        conflictAlgorithm: ConflictAlgorithm.replace,
      );
      await tx.delete('sport_laps',
          where: 'session_id = ?', whereArgs: [session.id]);
      for (final lap in session.laps) {
        await tx.insert('sport_laps', {
          'session_id': session.id,
          'lap_index': lap.index,
          'duration_seconds': lap.durationSeconds,
          'distance_m': lap.distanceMeters,
          'started_at': lap.startedAt?.toUtc().toIso8601String(),
        });
      }
    });
  }

  Future<List<SportSession>> loadSessions(String deviceId) async {
    final rows = await _db.query(
      'sport_sessions',
      where: 'device_id = ?',
      whereArgs: [deviceId],
      orderBy: 'start_utc DESC',
    );
    final out = <SportSession>[];
    for (final row in rows) {
      final lapRows = await _db.query(
        'sport_laps',
        where: 'session_id = ?',
        whereArgs: [row['id']],
        orderBy: 'lap_index ASC',
      );
      final merged = Map<String, Object?>.from(row)..['laps'] = lapRows;
      out.add(SportSession.fromDbMap(merged));
    }
    return out;
  }

  /// Upserts a SportOS daily stats log by log_id. A duplicate delivery updates
  /// the same row; an older snapshot never replaces a newer one.
  Future<bool> saveDailyStatsLog(DailyStatsLog log) async {
    final rows = await _db.query(
      'daily_stats_logs',
      columns: ['updated_at'],
      where: 'log_id = ?',
      whereArgs: [log.logId],
      limit: 1,
    );
    if (rows.isNotEmpty) {
      final existing = DateTime.tryParse(rows.first['updated_at'].toString());
      if (existing != null && existing.toUtc().isAfter(log.updatedAt.toUtc())) {
        return false;
      }
    }
    await _db.insert(
      'daily_stats_logs',
      {
        'log_id': log.logId,
        'device_id': log.deviceId,
        'source': log.source,
        'day': log.day,
        'updated_at': log.updatedAt.toUtc().toIso8601String(),
        'steps': log.steps,
        'step_goal': log.stepGoal,
        'schema_version': log.schemaVersion,
        'raw_json': jsonEncode(log.toJson()),
        'received_at': DateTime.now().millisecondsSinceEpoch,
      },
      conflictAlgorithm: ConflictAlgorithm.replace,
    );
    return true;
  }

  Future<void> saveDailyStatsLogs(List<DailyStatsLog> logs) async {
    for (final log in logs) {
      await saveDailyStatsLog(log);
    }
  }

  Future<List<DailyStatsLog>> loadDailyStatsLogs(String deviceId) async {
    final rows = await _db.query(
      'daily_stats_logs',
      where: 'device_id = ?',
      whereArgs: [deviceId],
      orderBy: 'day DESC',
    );
    final out = <DailyStatsLog>[];
    for (final row in rows) {
      try {
        final raw = Map<String, Object?>.from(
          jsonDecode(row['raw_json'].toString()) as Map,
        );
        final log = DailyStatsLog.fromJson(raw);
        out.add(log.copyWith(deviceId: row['device_id'].toString()));
      } catch (_) {
        // Ignore a damaged row; the watch can deliver the log again.
      }
    }
    return out;
  }

  Future<void> savePairedDevice({
    required String deviceId,
    required String name,
    required String profile,
  }) async {
    await _db.insert(
      'paired_devices',
      {
        'device_id': deviceId,
        'name': name,
        'profile': profile,
        'paired_at': DateTime.now().millisecondsSinceEpoch,
      },
      conflictAlgorithm: ConflictAlgorithm.replace,
    );
  }

  Future<void> setSyncCursor(String deviceId, String cursor) async {
    await _db.insert(
      'sync_cursor',
      {'device_id': deviceId, 'cursor': cursor},
      conflictAlgorithm: ConflictAlgorithm.replace,
    );
  }
}
