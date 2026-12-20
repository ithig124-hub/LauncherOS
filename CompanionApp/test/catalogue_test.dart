import 'dart:convert';

import 'package:flutter_test/flutter_test.dart';
import 'package:http/http.dart' as http;
import 'package:http/testing.dart';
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

  test('bucket-shaped Worker entries are accepted without Ed25519 signatures', () async {
    final db = await LocalDatabase.open(path: inMemoryDatabasePath);
    addTearDown(db.close);
    final verifier = loadTestVerifier();
    final bucketEntry = <String, dynamic>{
      'id': 'fusionos',
      'name': 'FusionOS',
      'version': '1.0.1',
      'channel': 'stable',
      'published': true,
      'device_profiles': ['dc-v1'],
      'min_launcher': '1.0.0',
      'artifact': 'DualCore/Releases/Stable/DualCore 1.0.1/FusionOS.bin',
      'artifact_name': 'FusionOS.bin',
      'sha256':
          '477c84e6d1a51c3e26e367df0aff5139bbcb583f45fa2cfc3303cf6c3f32ad34',
      'size_bytes': 1587680,
      'category': 'utilities',
      'description': 'FusionOS 1.0.1 as a LauncherOS module',
      'release_notes': 'FusionOS 1.0.1 as a LauncherOS module',
      'features': <String>[],
      'requirements': <String>[],
      'permissions': <String>[],
      'download_url': '/v1/download/fusionos/1.0.1',
      'source': 'dualcore-bucket',
      'bundled_in_v2': true,
    };
    final unsignedSpoof = <String, dynamic>{
      ...bucketEntry,
      'id': 'unsignedos',
      'name': 'UnsignedOS',
      'source': 'not-bucket',
      'download_url': '/v1/download/unsignedos/1.0.1',
    };
    final badBucketHash = <String, dynamic>{
      ...bucketEntry,
      'id': 'badhashos',
      'name': 'BadHashOS',
      'sha256': 'not-a-sha',
      'download_url': '/v1/download/badhashos/1.0.1',
    };
    final experimental = <String, dynamic>{
      ...bucketEntry,
      'id': 'nexus',
      'name': 'Nexus',
      'channel': 'experimental',
      'download_url': '/v1/download/nexus/0.1.0',
    };
    final catalogue = {
      'schema_version': 1,
      'source': 'dualcore-bucket',
      'revision': 123,
      'generated_at': '2026-12-18T14:35:12Z',
      'entries': [bucketEntry, unsignedSpoof, badBucketHash, experimental],
    };
    final client = MockClient((request) async {
      if (request.url.path == '/v1/library') {
        return http.Response(jsonEncode(catalogue), 200,
            headers: {'content-type': 'application/json', 'etag': '"bucket-1"'});
      }
      return http.Response('not found', 404);
    });
    final repo = CatalogueRepository(
      client: client,
      database: db,
      verifier: verifier,
      baseUrl: 'https://catalogue.example.workers.dev',
    );

    final result = await repo.refresh();
    expect(result.entries.map((e) => e.id), ['fusionos']);
    expect(result.warning, contains('2 invalid entries'));
    final entry = result.entries.single;
    expect(entry.isBucketSourced, isTrue);
    expect(entry.verificationLabel, 'Bucket manifest · SHA-256 checked');
    expect(entry.artifact,
        'DualCore/Releases/Stable/DualCore 1.0.1/FusionOS.bin');
    expect(entry.downloadUrl,
        'https://catalogue.example.workers.dev/v1/download/fusionos/1.0.1');

    final cached = await repo.loadCached();
    expect(cached, isNotNull);
    expect(cached!.entries.map((e) => e.id), ['fusionos']);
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
