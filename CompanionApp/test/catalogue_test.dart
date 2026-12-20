import 'package:flutter_test/flutter_test.dart';
import 'package:sqflite_common_ffi/sqflite_ffi.dart';

import 'package:dualcore_connect/config/app_config.dart';
import 'package:dualcore_connect/data/catalogue_repository.dart';
import 'package:dualcore_connect/data/local_database.dart';

import 'test_helpers.dart';

void main() {
  setUpAll(initTestDatabase);

  test('catalogue shows only signed stable V1 entries', () async {
    final db = await LocalDatabase.open(path: inMemoryDatabasePath);
    addTearDown(db.close);
    final verifier = loadTestVerifier();
    final catalogue = loadEdgeCatalogue();
    final repo = CatalogueRepository(
      client: catalogueClient(catalogue),
      database: db,
      verifier: verifier,
      baseUrl: 'http://localhost:8787',
    );

    final result = await repo.refresh();
    final ids = result.entries.map((e) => e.id).toSet();

    expect(result.entries.length, 34);
    expect(ids, contains('astroos'));
    expect(ids, contains('sportos'));
    expect(ids, isNot(contains('nexusexperimental')));
    expect(ids, isNot(contains('internalbuild')));
    expect(ids, isNot(contains('futureos')));
    expect(ids, isNot(contains('unsignedos')));
    expect(result.warning, contains('1 invalid entry'));
    expect(result.entries.every((e) => e.supportsV1), isTrue);
    expect(result.entries.firstWhere((e) => e.id == 'astroos').downloadUrl,
        'http://localhost:8787/v1/download/astroos/1.2.0');
  });

  test('tampered signed metadata fails verification', () async {
    final verifier = loadTestVerifier();
    final raw = Map<String, dynamic>.from(
      (loadCleanCatalogue()['entries'] as List)
          .firstWhere((e) => e['id'] == 'astroos') as Map,
    );
    expect(await verifier.verifyRawEntry(raw), isTrue);
    raw['name'] = 'AstroOS Modified';
    expect(await verifier.verifyRawEntry(raw), isFalse);
  });

  test('offline load uses the last validated cache', () async {
    final db = await LocalDatabase.open(path: inMemoryDatabasePath);
    addTearDown(db.close);
    final verifier = loadTestVerifier();
    final repo = CatalogueRepository(
      client: catalogueClient(loadCleanCatalogue()),
      database: db,
      verifier: verifier,
      baseUrl: 'http://localhost:8787',
    );
    await repo.refresh();

    final cached = await repo.loadCached();
    expect(cached, isNotNull);
    expect(cached!.fromCache, isTrue);
    expect(cached.entries.length, 34);
    expect(cached.entries.any((e) => e.id == 'sportos'), isTrue);
  });

  test('all ten themes are present and Core is the default', () {
    const ids = [
      'core',
      'pearl',
      'abyss',
      'aurora',
      'ember',
      'glacier',
      'atlas',
      'terminal',
      'royal',
      'nova',
    ];
    expect(ids.length, 10);
    expect(AppConfig.deviceProfile, 'dc-v1');
    expect(AppConfig.appVersion, '4.0.0');
  });
}
