import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:sqflite_common_ffi/sqflite_ffi.dart';

import 'package:dualcore_connect/app.dart';
import 'package:dualcore_connect/data/app_state.dart';
import 'package:dualcore_connect/data/catalogue_repository.dart';
import 'package:dualcore_connect/data/install_service.dart';
import 'package:dualcore_connect/data/local_database.dart';
import 'package:dualcore_connect/data/simulated_watch_transport.dart';

import 'test_helpers.dart';

void main() {
  setUpAll(initTestDatabase);

  testWidgets('five destinations open and the mock catalogue is visible',
      (tester) async {
    tester.view.physicalSize = const Size(390, 844);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);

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

    await tester.pumpWidget(CompanionApp(state: state));
    await tester.pumpAndSettle();

    expect(find.text('DualCore Connect'), findsOneWidget);
    expect(find.text('Simulated watch'), findsOneWidget);

    await tester.tap(find.text('Library').last);
    await tester.pumpAndSettle();
    expect(find.text('AstroOS'), findsOneWidget);
    expect(find.text('Signed stable metadata'), findsOneWidget);

    await tester.tap(find.text('Device').last);
    await tester.pumpAndSettle();
    expect(find.text('Installed systems'), findsOneWidget);
    expect(find.text('LauncherOS'), findsWidgets);

    await tester.tap(find.text('Settings').last);
    await tester.pumpAndSettle();
    expect(find.text('Strava connection'), findsOneWidget);
    expect(find.text('Connect Strava (phase 3)'), findsOneWidget);

    await tester.tap(find.text('Activity').last);
    await tester.pumpAndSettle();
    expect(find.text('No SportOS sessions yet'), findsOneWidget);
  });
}
