import 'dart:convert';

import 'package:flutter_secure_storage/flutter_secure_storage.dart';

import '../models/strava_models.dart';

/// Per-phone token storage. Unlink clears only this key.
abstract class StravaTokenStore {
  Future<StravaTokens?> read();
  Future<void> write(StravaTokens tokens);
  Future<void> clear();
}

class SecureStravaTokenStore implements StravaTokenStore {
  SecureStravaTokenStore({FlutterSecureStorage? storage})
      : _storage = storage ?? const FlutterSecureStorage();

  static const String tokenKey = 'dualcore.strava.tokens.v1';
  final FlutterSecureStorage _storage;

  @override
  Future<StravaTokens?> read() async {
    final raw = await _storage.read(key: tokenKey);
    if (raw == null || raw.trim().isEmpty) return null;
    try {
      final map = Map<String, Object?>.from(jsonDecode(raw) as Map);
      return StravaTokens.fromJson(map);
    } catch (_) {
      // A damaged entry cannot be used. Treat it as not linked.
      return null;
    }
  }

  @override
  Future<void> write(StravaTokens tokens) async {
    await _storage.write(key: tokenKey, value: jsonEncode(tokens.toJson()));
  }

  @override
  Future<void> clear() async {
    await _storage.delete(key: tokenKey);
  }
}

/// In-memory token store for tests and for app instances without secure
/// storage wired in. Each instance represents one phone.
class MemoryStravaTokenStore implements StravaTokenStore {
  MemoryStravaTokenStore([StravaTokens? initial]) : _tokens = initial;

  StravaTokens? _tokens;
  int writeCount = 0;
  int clearCount = 0;

  @override
  Future<StravaTokens?> read() async => _tokens;

  @override
  Future<void> write(StravaTokens tokens) async {
    _tokens = tokens;
    writeCount++;
  }

  @override
  Future<void> clear() async {
    _tokens = null;
    clearCount++;
  }
}
