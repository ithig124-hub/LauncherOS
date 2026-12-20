import 'dart:convert';
import 'dart:ffi';
import 'dart:io';
import 'dart:typed_data';

import 'package:http/http.dart' as http;
import 'package:http/testing.dart';
import 'package:sqflite/sqflite.dart' as sqflite;
import 'package:sqflite_common_ffi/sqflite_ffi.dart';
import 'package:sqlite3/open.dart';

import 'package:dualcore_connect/security/package_verifier.dart';

void initTestDatabase() {
  sqfliteFfiInit();
  if (Platform.isLinux) {
    open.overrideFor(
      OperatingSystem.linux,
      () => DynamicLibrary.open('libsqlite3.so.0'),
    );
  }
  sqflite.databaseFactory = databaseFactoryFfiNoIsolate;
}

Uint8List mockArtifactBytes(String id, String version, int size) {
  final seed = utf8.encode('DualCore V1 mock firmware\n$id\n$version\n');
  final out = Uint8List(size);
  for (var i = 0; i < size; i++) {
    out[i] = seed[i % seed.length] ^ ((i * 31 + 7) & 0xff);
  }
  return out;
}

Map<String, dynamic> loadCleanCatalogue() {
  return Map<String, dynamic>.from(
    jsonDecode(File('mock_service/fixtures/catalogue.json').readAsStringSync())
        as Map,
  );
}

Map<String, dynamic> loadEdgeCatalogue() {
  return Map<String, dynamic>.from(
    jsonDecode(File('test/fixtures/edge_catalogue.json').readAsStringSync())
        as Map,
  );
}

PackageVerifier loadTestVerifier() {
  return PackageVerifier(
      File('assets/signing_public_key.pem').readAsStringSync());
}

http.Client catalogueClient(Map<String, dynamic> catalogue,
    {bool corruptArtifact = false}) {
  final entries = (catalogue['entries'] as List).whereType<Map>().toList();
  return MockClient((request) async {
    if (request.url.path == '/v1/library') {
      return http.Response(
        jsonEncode(catalogue),
        200,
        headers: {'content-type': 'application/json', 'etag': '"mock-rev-1"'},
      );
    }
    final download =
        RegExp(r'^/v1/download/([^/]+)/([^/]+)$').firstMatch(request.url.path);
    if (download != null) {
      final id = download.group(1)!;
      final version = Uri.decodeComponent(download.group(2)!);
      Map? found;
      for (final raw in entries) {
        if (raw['id'] == id && raw['version'] == version) {
          found = raw;
          break;
        }
      }
      if (found == null) return http.Response('not found', 404);
      final bytes =
          mockArtifactBytes(id, version, (found['size_bytes'] as num).toInt());
      if (corruptArtifact) {
        bytes[0] = bytes[0] ^ 0xff;
      }
      return http.Response.bytes(bytes, 200,
          headers: {'content-type': 'application/octet-stream'});
    }
    return http.Response('not found', 404);
  });
}
