import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:http/http.dart' as http;
import 'package:sqflite_common_ffi/sqflite_ffi.dart';

import 'package:dualcore_connect/data/app_state.dart';
import 'package:dualcore_connect/data/catalogue_repository.dart';
import 'package:dualcore_connect/data/install_service.dart';
import 'package:dualcore_connect/data/local_database.dart';
import 'package:dualcore_connect/data/simulated_watch_transport.dart';
import 'package:dualcore_connect/data/strava_service.dart';
import 'package:dualcore_connect/data/strava_tcx.dart';
import 'package:dualcore_connect/data/strava_token_store.dart';
import 'package:dualcore_connect/models/activity_record.dart';
import 'package:dualcore_connect/models/strava_models.dart';

import 'fake_strava_server.dart';
import 'test_helpers.dart';

const String _dailyLogId = 'sportos-2026-12-20';
const String _sessionLogId = 'sportos-20261220_061500_00000042';
const String _csvPath =
    '/WATCH/workouts/session_20261220_061500_00000042.csv';

DailyStatsLog _dailyLog() => DailyStatsLog(
      schemaVersion: 1,
      logId: _dailyLogId,
      deviceId: 'dc-v1',
      source: 'sportos',
      day: '2026-12-20',
      updatedAt: DateTime.utc(2026, 12, 20, 18, 22),
      steps: 4321,
      stepGoal: 8000,
    );

WatchWorkoutUpload _upload({
  String logId = _sessionLogId,
  String dailyLogId = _dailyLogId,
  String csvPath = _csvPath,
  String state = 'queued',
}) =>
    WatchWorkoutUpload(
      schemaVersion: 1,
      logId: logId,
      dailyLogId: dailyLogId,
      csvPath: csvPath,
      sport: 'RUN',
      startUtc: DateTime.utc(2026, 12, 20, 6),
      durationSeconds: 1800,
      state: state,
      updatedAt: DateTime.utc(2026, 12, 20, 6, 30),
    );

String _workoutCsv({
  String sport = 'RUN',
  String duration = '1800',
  String distanceKm = '2.500',
  String distanceSource = 'step and stride estimate',
  String laps = '1,1.000,300,300,300000\n2,1.500,1500,300,1500000',
}) =>
    '''# SportOS v5 session; estimated stride distance unless event distance is entered
sport,$sport
mode,FREE
duration_sec,$duration
distance_km,$distanceKm
steps,2500
calories,100.0
avg_pace_sec_per_km,300
# laps
idx,km,sec,pace_sec_per_km,duration_ms
$laps
event,
result_units,
distance_source,$distanceSource
score_a,0
score_b,0
makes,0
misses,0
best_streak,0
duration_ms,${int.tryParse(duration) != null ? int.parse(duration) * 1000 : 0}
''';

class _Harness {
  _Harness({
    required this.server,
    required this.state,
    required this.transport,
    required this.store,
    required this.serviceClient,
    required this.browser,
  });
  final FakeStravaServer server;
  final AppState state;
  final SimulatedWatchTransport transport;
  final MemoryStravaTokenStore store;
  final http.Client serviceClient;
  final FakeStravaBrowser browser;
}

Future<_Harness> _buildHarness({
  StravaTokens? initialTokens,
  MemoryStravaTokenStore? tokenStore,
  FixedNetworkPolicy? network,
  bool dropFirstUploadResponse = false,
}) async {
  final server = FakeStravaServer();
  await server.start();
  addTearDown(server.close);

  final db = await LocalDatabase.open(path: inMemoryDatabasePath);
  addTearDown(db.close);
  final verifier = loadTestVerifier();
  final plainClient = http.Client();
  addTearDown(plainClient.close);
  final catalogueClientForState = catalogueClient(loadCleanCatalogue());
  final catalogue = CatalogueRepository(
    client: catalogueClientForState,
    database: db,
    verifier: verifier,
    baseUrl: 'http://localhost:8787',
  );
  final transport = SimulatedWatchTransport();
  final installs = InstallService(
    client: plainClient,
    verifier: verifier,
    transport: transport,
    tempDirectoryProvider: () async => Directory.systemTemp,
  );
  final store = tokenStore ?? MemoryStravaTokenStore(initialTokens);
  final browser = FakeStravaBrowser(plainClient);
  final serviceHttp = dropFirstUploadResponse
      ? DropFirstUploadResponseClient(plainClient)
      : plainClient;
  final service = StravaService(
    client: serviceHttp,
    workerBaseUrl: server.baseUrl,
    apiBaseUrl: server.apiBaseUrl,
    browser: browser,
    tokenStore: store,
    network: network ?? FixedNetworkPolicy(),
    pollInterval: Duration.zero,
    maxPollAttempts: 3,
  );
  final state = AppState(
    database: db,
    catalogue: catalogue,
    transport: transport,
    installs: installs,
    strava: service,
  );
  await state.init();
  return _Harness(
    server: server,
    state: state,
    transport: transport,
    store: store,
    serviceClient: plainClient,
    browser: browser,
  );
}

void _seedWatch(_Harness h, {WatchWorkoutUpload? upload, String? csv}) {
  final u = upload ?? _upload();
  h.transport.receiveDailyStatsLogForTest(_dailyLog());
  h.transport.receiveWorkoutUploadForTest(
    upload: u,
    csvText: csv ?? _workoutCsv(),
  );
}

Future<void> _link(_Harness h) async {
  await h.state.connectStrava();
  expect(h.state.stravaLinked, isTrue, reason: h.state.stravaWarning);
}

void main() {
  setUpAll(initTestDatabase);

  test('full OAuth PKCE link and TCX upload path against fake Strava server',
      () async {
    final h = await _buildHarness();
    _seedWatch(h);

    await _link(h);

    expect(h.browser.lastAuthorizationUrl!.path, '/oauth/start');
    expect(h.browser.lastAuthorizationUrl!.queryParameters['state'],
        isNotEmpty);
    expect(
        h.browser.lastAuthorizationUrl!.queryParameters['code_challenge_method'],
        'S256');
    expect(h.browser.lastAuthorizationUrl!.queryParameters['code_challenge'],
        isNotEmpty);
    expect(h.browser.lastStravaAuthorizeUrl!.queryParameters['client_id'],
        'fake-strava-client-id');
    expect(h.server.tokenExchanges, 1);
    final tokens = await h.store.read();
    expect(tokens, isNotNull);
    expect(tokens!.accessToken, isNotEmpty);
    expect(h.state.stravaUploadEnabled, isFalse);
    expect(h.state.stravaWifiOnly, isTrue);
    await h.state.syncWatchStrava();
    expect(h.state.sessions.length, 1);
    expect(h.state.sessions.single.uploadState, StravaUploadState.queued);

    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();

    expect(h.state.sessions.single.uploadState, StravaUploadState.uploaded);
    expect(h.state.sessions.single.stravaActivityId, '900001');
    expect(h.server.activities.length, 1);
    final activity = h.server.activities.values.single;
    expect(activity.externalId, _sessionLogId);
    expect(activity.activityType, 'Run');
    final tcx = activity.tcx;
    expect(tcx, contains('<Activity Sport="Running">'));
    expect(tcx, contains('<Id>2026-12-20T06:00:00Z</Id>'));
    expect(tcx, contains('<TotalTimeSeconds>300.000</TotalTimeSeconds>'));
    expect(tcx, contains('<TotalTimeSeconds>1500.000</TotalTimeSeconds>'));
    expect(tcx, contains('<DistanceMeters>1000.0</DistanceMeters>'));
    expect(tcx, contains('<DistanceMeters>1500.0</DistanceMeters>'));
    expect(tcx, isNot(contains('HeartRateBpm')));
    expect(tcx, isNot(contains('<Position')));
    expect(tcx, isNot(contains('LatitudeDegrees')));
    expect(tcx, isNot(contains('LongitudeDegrees')));
    expect(
      h.transport.workoutUploadForTest(_sessionLogId)!.state,
      'uploaded',
    );
    expect(
      h.transport.workoutUploadForTest(_sessionLogId)!.stravaActivityId,
      '900001',
    );
  });

  test('duplicate log_id delivery and repeat upload make one activity',
      () async {
    final h = await _buildHarness();
    _seedWatch(h);
    await _link(h);
    await h.state.syncWatchStrava();
    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();
    expect(h.server.activities.length, 1);
    expect(h.server.uploadPosts, 1);

    // The same sidecar and CSV arrive again from the watch.
    h.transport.receiveWorkoutUploadForTest(
      upload: _upload(state: 'queued'),
      csvText: _workoutCsv(),
    );
    await h.state.syncWatchStrava();
    await h.state.processStravaQueue();
    expect(h.state.sessions.length, 1);
    expect(h.state.sessions.single.uploadState, StravaUploadState.uploaded);
    expect(h.state.sessions.single.stravaActivityId, '900001');
    expect(h.server.activities.length, 1);
    expect(h.server.uploadPosts, 1);
  });

  test('lost upload response retries with the same log_id and keeps one activity',
      () async {
    final h = await _buildHarness(dropFirstUploadResponse: true);
    _seedWatch(h);
    await _link(h);
    await h.state.syncWatchStrava();
    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();

    expect(h.state.sessions.single.uploadState, StravaUploadState.failed);
    expect(h.server.uploadPosts, 1);
    expect(h.server.uploads.length, 1,
        reason: 'The fake server accepted the first upload.');
    expect(h.server.activities, isEmpty,
        reason: 'No poll response arrived before the connection was lost.');

    await h.state.retryStravaUpload(_sessionLogId);
    expect(h.state.sessions.single.uploadState, StravaUploadState.uploaded);
    expect(h.server.uploads.length, 1,
        reason: 'Retry must reuse external_id/log_id and must not create a second upload.');
    expect(h.server.activities.length, 1,
        reason: 'Retry must keep one Strava activity.');
    expect(h.server.uploadPosts, 2);
  });

  test('token refresh failure marks the session failed and uploads nothing',
      () async {
    final expired = StravaTokens(
      accessToken: 'old-access',
      refreshToken: 'invalid-refresh',
      expiresAt: DateTime.utc(2020, 1, 1),
    );
    final h = await _buildHarness(initialTokens: expired);
    _seedWatch(h);
    expect(h.state.stravaLinked, isTrue);
    await h.state.syncWatchStrava();
    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();

    expect(h.server.refreshCalls, 1);
    expect(h.state.sessions.single.uploadState, StravaUploadState.failed);
    expect(h.state.stravaWarning, contains('refresh'));
    expect(h.server.activities, isEmpty);
    expect(h.server.uploadPosts, 0);
    expect(
      h.transport.workoutUploadForTest(_sessionLogId)!.state,
      'failed',
    );
  });

  test('unlink clears only this phone token and stops uploads', () async {
    final phoneA = MemoryStravaTokenStore(
      StravaTokens(
        accessToken: 'fake-access-1',
        refreshToken: 'fake-refresh-1',
        expiresAt: DateTime.now().toUtc().add(const Duration(hours: 4)),
      ),
    );
    final phoneB = MemoryStravaTokenStore(
      StravaTokens(
        accessToken: 'fake-access-1',
        refreshToken: 'fake-refresh-1',
        expiresAt: DateTime.now().toUtc().add(const Duration(hours: 4)),
      ),
    );
    final h = await _buildHarness(tokenStore: phoneA);
    expect(h.state.stravaLinked, isTrue);
    await h.state.unlinkStrava();

    expect(await phoneA.read(), isNull);
    expect(h.store.clearCount, 1);
    expect(h.state.stravaLinked, isFalse);
    expect(await phoneB.read(), isNotNull);
    expect(phoneB.clearCount, 0);

    _seedWatch(h);
    await h.state.syncWatchStrava();
    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();
    expect(h.server.activities, isEmpty);
    expect(h.state.sessions.single.uploadState, StravaUploadState.queued);
  });

  test('empty, bad and mismatched logs fail without uploading', () async {
    expect(() => parseWorkoutCsv(''), throwsFormatException);
    expect(() => parseWorkoutCsv('sport,RUN\nduration_sec,0\n'),
        throwsFormatException);
    expect(
      () => buildTcx(
        upload: _upload(),
        csvText: _workoutCsv(),
        dailyLog: DailyStatsLog(
          schemaVersion: 1,
          logId: 'sportos-2026-12-21',
          deviceId: 'dc-v1',
          source: 'sportos',
          day: '2026-12-21',
          updatedAt: DateTime.utc(2026, 12, 21, 1),
          steps: 1,
          stepGoal: 8000,
        ),
      ),
      throwsFormatException,
    );

    final h = await _buildHarness();
    await _link(h);
    h.transport.receiveDailyStatsLogForTest(_dailyLog());
    h.transport.receiveWorkoutUploadForTest(
      upload: _upload(
        logId: 'sportos-empty',
        csvPath: '/WATCH/workouts/session_empty.csv',
      ),
      csvText: '',
    );
    h.transport.receiveWorkoutUploadForTest(
      upload: _upload(
        logId: 'sportos-bad',
        csvPath: '/WATCH/workouts/session_bad.csv',
      ),
      csvText: 'sport,RUN\nduration_sec,abc\n',
    );
    await h.state.syncWatchStrava();
    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();

    expect(h.state.sessions.length, 2);
    expect(
      h.state.sessions.every((s) => s.uploadState == StravaUploadState.failed),
      isTrue,
    );
    expect(h.server.activities, isEmpty);
    expect(h.server.uploadPosts, 0);
  });

  test('Wi-Fi only defaults on and blocks upload on mobile data', () async {
    final h = await _buildHarness(network: FixedNetworkPolicy(wifi: false));
    _seedWatch(h);
    await _link(h);
    await h.state.syncWatchStrava();
    expect(h.state.stravaWifiOnly, isTrue);
    await h.state.setStravaUploadEnabled(true);
    await h.state.processStravaQueue();

    expect(h.state.stravaWarning, contains('Wi-Fi'));
    expect(h.state.sessions.single.uploadState, StravaUploadState.queued);
    expect(h.server.activities, isEmpty);

    await h.state.setStravaWifiOnly(false);
    await h.state.processStravaQueue();
    expect(h.state.sessions.single.uploadState, StravaUploadState.uploaded);
    expect(h.server.activities.length, 1);
  });

  test('sport mapping and TCX omit unmeasured distance', () {
    expect(mapSportOSSport('RUN').stravaActivityType, 'Run');
    expect(mapSportOSSport('WALK').stravaActivityType, 'Walk');
    expect(mapSportOSSport('CYCLE').tcxSport, 'Biking');
    expect(mapSportOSSport('SOCCER').stravaActivityType, 'Workout');

    final noDistance = buildTcx(
      upload: _upload(),
      csvText: _workoutCsv(
        sport: 'CYCLE',
        distanceKm: '0.000',
        distanceSource: 'not measured',
        laps: '',
      ),
      dailyLog: _dailyLog(),
    );
    expect(noDistance.activityType, 'Ride');
    expect(noDistance.xml, contains('<Activity Sport="Biking">'));
    expect(noDistance.xml, isNot(contains('DistanceMeters')));
    expect(noDistance.xml, contains('<TotalTimeSeconds>1800.000</TotalTimeSeconds>'));
    expect(noDistance.xml, isNot(contains('HeartRateBpm')));
    expect(noDistance.xml, isNot(contains('<Position')));
  });

  test('daily JSON fixture still parses after Strava additions', () {
    final raw = Map<String, Object?>.from(
      jsonDecode(File('test/fixtures/daily_stats_log.json').readAsStringSync())
          as Map,
    );
    expect(DailyStatsLog.fromJson(raw).logId, _dailyLogId);
  });
}
