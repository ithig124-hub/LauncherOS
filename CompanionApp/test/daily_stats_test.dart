import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:sqflite_common_ffi/sqflite_ffi.dart';

import 'package:dualcore_connect/data/app_state.dart';
import 'package:dualcore_connect/data/catalogue_repository.dart';
import 'package:dualcore_connect/data/install_service.dart';
import 'package:dualcore_connect/data/local_database.dart';
import 'package:dualcore_connect/data/simulated_watch_transport.dart';
import 'package:dualcore_connect/models/activity_record.dart';

import 'test_helpers.dart';

DailyStatsLog _log(
    {int steps = 4321,
    DateTime? updatedAt,
    String logId = 'sportos-2026-12-20'}) {
  return DailyStatsLog(
    schemaVersion: 1,
    logId: logId,
    deviceId: 'dc-v1',
    source: 'sportos',
    day: '2026-12-20',
    updatedAt: updatedAt ?? DateTime.utc(2026, 12, 20, 18, 22),
    steps: steps,
    stepGoal: 8000,
    weekDistanceKm: 12.5,
    weekGoalKm: 20,
    xp: 140,
    level: 2,
    streak: 3,
  );
}

void main() {
  setUpAll(initTestDatabase);

  test('watch-shaped daily stats JSON parses with all fields', () {
    final raw = Map<String, Object?>.from(
      jsonDecode(File('test/fixtures/daily_stats_log.json').readAsStringSync())
          as Map,
    );
    final log = DailyStatsLog.fromJson(raw);
    expect(log.logId, 'sportos-2026-12-20');
    expect(log.day, '2026-12-20');
    expect(log.steps, 4321);
    expect(log.stepGoal, 8000);
    expect(log.weekDistanceKm, 12.5);
    expect(log.xp, 140);
    expect(log.updatedAt, DateTime.utc(2026, 12, 20, 18, 22));
  });

  test('invalid daily logs are rejected', () {
    final base = Map<String, Object?>.from(
      jsonDecode(File('test/fixtures/daily_stats_log.json').readAsStringSync())
          as Map,
    );
    for (final change in <Map<String, Object?>>[
      {'schema_version': 2},
      {'log_id': ''},
      {'day': '20-12-2026'},
      {'updated_at': 'not a date'},
      {'steps': -1},
    ]) {
      final bad = Map<String, Object?>.from(base)..addAll(change);
      expect(() => DailyStatsLog.fromJson(bad), throwsFormatException);
    }
  });

  test('the same log saved twice stays one row and older data never wins',
      () async {
    final db = await LocalDatabase.open(path: inMemoryDatabasePath);
    addTearDown(db.close);
    final first = _log();

    expect(await db.saveDailyStatsLog(first), isTrue);
    expect(await db.saveDailyStatsLog(first), isTrue);
    var stored = await db.loadDailyStatsLogs('dc-v1');
    expect(stored.length, 1);
    expect(stored.single.steps, 4321);

    expect(
      await db.saveDailyStatsLog(
        _log(steps: 5200, updatedAt: DateTime.utc(2026, 12, 20, 19, 0)),
      ),
      isTrue,
    );
    expect(
      await db.saveDailyStatsLog(
        _log(steps: 4000, updatedAt: DateTime.utc(2026, 12, 20, 18, 0)),
      ),
      isFalse,
    );
    stored = await db.loadDailyStatsLogs('dc-v1');
    expect(stored.length, 1);
    expect(stored.single.steps, 5200);
    expect(stored.single.updatedAt, DateTime.utc(2026, 12, 20, 19, 0));
  });

  test('app accepts repeated delivery from SportOS and LauncherOS once',
      () async {
    final db = await LocalDatabase.open(path: inMemoryDatabasePath);
    addTearDown(db.close);
    final verifier = loadTestVerifier();
    final client = catalogueClient(loadCleanCatalogue());
    final catalogue = CatalogueRepository(
      client: client,
      database: db,
      verifier: verifier,
      baseUrl: 'http://localhost:8787',
    );
    final transport = SimulatedWatchTransport();
    final installs = InstallService(
      client: client,
      verifier: verifier,
      transport: transport,
      tempDirectoryProvider: () async => Directory.systemTemp,
    );
    final state = AppState(
      database: db,
      catalogue: catalogue,
      transport: transport,
      installs: installs,
    );
    await state.init();

    final log = _log();
    transport.receiveDailyStatsLogForTest(log);
    transport.receiveDailyStatsLogForTest(log);
    await state.syncWatchLogs();
    await state.syncWatchLogs();
    await state.acceptDailyStatsLogs([log, log]);

    expect(state.dailyLogs.length, 1);
    expect(state.dailyLogs.single.steps, 4321);
    expect(state.dailyLogs.single.deviceId, 'dc-v1-sim-001');

    transport.receiveDailyStatsLogForTest(
      _log(steps: 5300, updatedAt: DateTime.utc(2026, 12, 20, 19, 5)),
    );
    await state.syncWatchLogs();
    expect(state.dailyLogs.length, 1);
    expect(state.dailyLogs.single.steps, 5300);
  });
}
