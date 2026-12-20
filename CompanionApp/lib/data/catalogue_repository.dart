import 'dart:convert';

import 'package:http/http.dart' as http;

import '../config/app_config.dart';
import '../models/catalog_entry.dart';
import '../security/package_verifier.dart';
import 'local_database.dart';

class CatalogueException implements Exception {
  CatalogueException(this.message);
  final String message;
  @override
  String toString() => message;
}

class CatalogueResult {
  CatalogueResult({
    required this.entries,
    required this.fromCache,
    required this.fetchedAt,
    required this.revision,
    this.warning,
  });

  final List<CatalogueEntry> entries;
  final bool fromCache;
  final DateTime? fetchedAt;
  final int revision;
  final String? warning;
}

class CatalogueRepository {
  CatalogueRepository({
    required http.Client client,
    required LocalDatabase database,
    required PackageVerifier verifier,
    String? baseUrl,
  })  : _client = client,
        _db = database,
        _verifier = verifier,
        _baseUrl =
            (baseUrl ?? AppConfig.catalogBaseUrl).replaceAll(RegExp(r'/$'), '');

  final http.Client _client;
  final LocalDatabase _db;
  final PackageVerifier _verifier;
  final String _baseUrl;

  String get baseUrl => _baseUrl;

  Future<CatalogueResult?> loadCached() async {
    final cached = await _db.loadCatalogueCache();
    if (cached == null) return null;
    final approved = await _approveEntries(cached.entries);
    if (approved.entries.isEmpty && cached.entries.isNotEmpty) return null;
    return CatalogueResult(
      entries: approved.entries,
      fromCache: true,
      fetchedAt: cached.fetchedAt,
      revision: cached.revision,
      warning: approved.rejected > 0
          ? '${approved.rejected} cached entr${approved.rejected == 1 ? 'y was' : 'ies were'} rejected.'
          : null,
    );
  }

  Future<CatalogueResult> refresh() async {
    final cached = await _db.loadCatalogueCache();
    final headers = <String, String>{'Accept': 'application/json'};
    if (cached?.etag != null && cached!.etag!.isNotEmpty) {
      headers['If-None-Match'] = cached.etag!;
    }

    http.Response response;
    try {
      response = await _client
          .get(Uri.parse('$_baseUrl/v1/library'), headers: headers)
          .timeout(const Duration(seconds: 12));
    } catch (e) {
      throw CatalogueException('Cannot reach the catalogue service.');
    }

    if (response.statusCode == 304) {
      if (cached == null) {
        throw CatalogueException('Catalogue returned 304 without a cache.');
      }
      final approved = await _approveEntries(cached.entries);
      return CatalogueResult(
        entries: approved.entries,
        fromCache: true,
        fetchedAt: cached.fetchedAt,
        revision: cached.revision,
        warning: approved.rejected > 0
            ? '${approved.rejected} entr${approved.rejected == 1 ? 'y was' : 'ies were'} rejected.'
            : null,
      );
    }

    if (response.statusCode != 200) {
      throw CatalogueException(
          'Catalogue service returned ${response.statusCode}.');
    }

    Map<String, dynamic> body;
    try {
      body = Map<String, dynamic>.from(jsonDecode(response.body) as Map);
    } catch (_) {
      throw CatalogueException('Catalogue response is not valid JSON.');
    }
    if (body['schema_version'] != 1) {
      throw CatalogueException('Unsupported catalogue schema version.');
    }
    final rawEntries = (body['entries'] as List? ?? const [])
        .whereType<Map>()
        .map((e) => Map<String, dynamic>.from(e))
        .toList(growable: false);
    final approved = await _approveEntries(rawEntries);
    final revision = (body['revision'] as num?)?.toInt() ?? 0;
    final generatedAt = (body['generated_at'] ?? '').toString();
    final now = DateTime.now();
    await _db.saveCatalogue(
      revision: revision,
      generatedAt: generatedAt,
      etag: response.headers['etag'],
      entries: approved.entries.map((e) => e.raw).toList(growable: false),
      fetchedAt: now,
    );

    return CatalogueResult(
      entries: approved.entries,
      fromCache: false,
      fetchedAt: now,
      revision: revision,
      warning: approved.rejected > 0
          ? '${approved.rejected} invalid entr${approved.rejected == 1 ? 'y was' : 'ies were'} ignored.'
          : null,
    );
  }

  Future<_ApprovedEntries> _approveEntries(
      List<Map<String, dynamic>> rawEntries) async {
    final entries = <CatalogueEntry>[];
    var rejected = 0;
    for (final raw in rawEntries) {
      final channel = (raw['channel'] ?? '').toString();
      final published = raw['published'] == true;
      final profiles = (raw['device_profiles'] as List? ?? const [])
          .map((e) => e.toString())
          .toList(growable: false);
      // Experimental, unpublished and incompatible builds never reach the UI.
      if (channel != 'stable' ||
          !published ||
          !profiles.contains(AppConfig.deviceProfile)) {
        continue;
      }
      final ok = raw['source'] == 'dualcore-bucket'
          ? _isValidBucketEntry(raw)
          : await _verifier.verifyRawEntry(raw);
      if (!ok) {
        rejected++;
        continue;
      }
      try {
        entries.add(CatalogueEntry.fromJson(raw, baseUrl: _baseUrl));
      } catch (_) {
        rejected++;
      }
    }
    entries
        .sort((a, b) => a.name.toLowerCase().compareTo(b.name.toLowerCase()));
    return _ApprovedEntries(entries, rejected);
  }

  /// Entries from the read-only bucket Worker use the real R2 release
  /// manifest fields and do not carry an Ed25519 signature. They are accepted
  /// only when the required stable fields and bucket paths are valid. The app
  /// still checks the downloaded package SHA-256 before install.
  bool _isValidBucketEntry(Map<String, dynamic> raw) {
    final id = raw['id'];
    if (id is! String || !RegExp(r'^[a-z0-9][a-z0-9_-]*$').hasMatch(id)) {
      return false;
    }
    final version = raw['version'];
    if (version is! String || version.trim().isEmpty || version.contains('/')) {
      return false;
    }
    final sha = raw['sha256'];
    if (sha is! String || !RegExp(r'^[a-fA-F0-9]{64}$').hasMatch(sha)) {
      return false;
    }
    final size = raw['size_bytes'];
    if (size is! num || size <= 0 || size != size.toInt()) return false;
    final artifact = raw['artifact'];
    if (artifact is! String ||
        artifact.contains('..') ||
        artifact.contains('\\') ||
        !(artifact.startsWith('DualCore/Releases/Stable/') ||
            artifact.startsWith('Full Library/'))) {
      return false;
    }
    final artifactName = raw['artifact_name'];
    if (artifactName is! String ||
        !RegExp(r'^[A-Za-z0-9_. -]+\.bin$', caseSensitive: false)
            .hasMatch(artifactName)) {
      return false;
    }
    final downloadUrl = raw['download_url'];
    if (downloadUrl is! String || !downloadUrl.startsWith('/v1/download/')) {
      return false;
    }
    return true;
  }
}

class _ApprovedEntries {
  _ApprovedEntries(this.entries, this.rejected);
  final List<CatalogueEntry> entries;
  final int rejected;
}
