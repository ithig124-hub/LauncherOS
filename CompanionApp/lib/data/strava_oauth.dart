import 'dart:async';
import 'dart:convert';
import 'dart:math';

import 'package:app_links/app_links.dart';
import 'package:crypto/crypto.dart';
import 'package:http/http.dart' as http;
import 'package:url_launcher/url_launcher.dart';

import '../models/strava_models.dart';
import 'strava_token_store.dart';

class StravaAuthException implements Exception {
  StravaAuthException(this.message);
  final String message;
  @override
  String toString() => message;
}

class PkcePair {
  PkcePair(this.verifier, this.challenge);
  final String verifier;
  final String challenge;
}

String _randomUrlSafe(Random random, int byteCount) {
  final bytes = List<int>.generate(byteCount, (_) => random.nextInt(256));
  return base64UrlEncode(bytes).replaceAll('=', '');
}

PkcePair createPkcePair([Random? random]) {
  final rng = random ?? Random.secure();
  final verifier = _randomUrlSafe(rng, 32); // 43 characters
  final digest = sha256.convert(ascii.encode(verifier));
  return PkcePair(verifier, base64UrlEncode(digest.bytes).replaceAll('=', ''));
}

String createOAuthState([Random? random]) =>
    _randomUrlSafe(random ?? Random.secure(), 16);

/// Opens the system browser and waits for the app callback URI.
abstract class StravaBrowser {
  Future<Uri> authorize(
    Uri authorizationUrl, {
    required Uri callbackUri,
    required Duration timeout,
  });
}

class AppLinksStravaBrowser implements StravaBrowser {
  AppLinksStravaBrowser({AppLinks? appLinks}) : _appLinks = appLinks ?? AppLinks();
  final AppLinks _appLinks;

  bool _matches(Uri uri, Uri callback) =>
      uri.scheme == callback.scheme &&
      uri.host == callback.host &&
      uri.path == callback.path;

  @override
  Future<Uri> authorize(
    Uri authorizationUrl, {
    required Uri callbackUri,
    required Duration timeout,
  }) async {
    final completer = Completer<Uri>();
    StreamSubscription<Uri>? subscription;
    subscription = _appLinks.uriLinkStream.listen((uri) {
      if (_matches(uri, callbackUri) && !completer.isCompleted) {
        completer.complete(uri);
      }
    });
    try {
      final initial = await _appLinks.getInitialLink();
      if (initial != null && _matches(initial, callbackUri) && !completer.isCompleted) {
        completer.complete(initial);
      }
      final opened = await launchUrl(
        authorizationUrl,
        mode: LaunchMode.externalApplication,
      );
      if (!opened) {
        throw StravaAuthException('Could not open the system browser.');
      }
      return await completer.future.timeout(timeout);
    } on TimeoutException {
      throw StravaAuthException('Strava login timed out. Try again.');
    } finally {
      await subscription.cancel();
    }
  }
}

/// OAuth 2.0 Authorization Code with PKCE.
///
/// The Worker owns the Strava client id and secret. This class only sends the
/// PKCE challenge, state, code and verifier; it never holds the client secret.
class StravaOAuthService {
  StravaOAuthService({
    required this.client,
    required this.workerBaseUrl,
    required this.redirectUri,
    required this.browser,
    required this.tokenStore,
    this.timeout = const Duration(minutes: 5),
  });

  final http.Client client;
  final String workerBaseUrl;
  final Uri redirectUri;
  final StravaBrowser browser;
  final StravaTokenStore tokenStore;
  final Duration timeout;

  Uri buildStartUrl({required String state, required String challenge}) {
    final base = workerBaseUrl.endsWith('/')
        ? workerBaseUrl.substring(0, workerBaseUrl.length - 1)
        : workerBaseUrl;
    return Uri.parse('$base/oauth/start').replace(queryParameters: {
      'redirect_uri': redirectUri.toString(),
      'state': state,
      'code_challenge': challenge,
      'code_challenge_method': 'S256',
    });
  }

  Future<StravaTokens> connect() async {
    final pkce = createPkcePair();
    final state = createOAuthState();
    final startUrl = buildStartUrl(state: state, challenge: pkce.challenge);
    Uri callback;
    try {
      callback = await browser.authorize(
        startUrl,
        callbackUri: redirectUri,
        timeout: timeout,
      );
    } on StravaAuthException {
      rethrow;
    } catch (_) {
      throw StravaAuthException('Could not open the Strava login.');
    }
    if (callback.scheme != redirectUri.scheme ||
        callback.host != redirectUri.host ||
        callback.path != redirectUri.path) {
      throw StravaAuthException('The Strava callback did not match this app.');
    }
    final error = callback.queryParameters['error'];
    if (error != null && error.isNotEmpty) {
      throw StravaAuthException('Strava login was cancelled or refused.');
    }
    if (callback.queryParameters['state'] != state) {
      throw StravaAuthException('The Strava login state did not match.');
    }
    final code = (callback.queryParameters['code'] ?? '').trim();
    if (code.isEmpty) {
      throw StravaAuthException('Strava did not return an authorisation code.');
    }

    final base = workerBaseUrl.endsWith('/')
        ? workerBaseUrl.substring(0, workerBaseUrl.length - 1)
        : workerBaseUrl;
    http.Response response;
    try {
      response = await client.post(
        Uri.parse('$base/oauth/token'),
        headers: const {
          'content-type': 'application/json',
          'accept': 'application/json',
        },
        body: jsonEncode({
          'code': code,
          'code_verifier': pkce.verifier,
          'redirect_uri': redirectUri.toString(),
        }),
      );
    } catch (_) {
      throw StravaAuthException('Could not reach the Strava Worker.');
    }
    if (response.statusCode != 200) {
      throw StravaAuthException('The Strava Worker refused the login.');
    }
    StravaTokens tokens;
    try {
      final body = Map<String, Object?>.from(jsonDecode(response.body) as Map);
      tokens = StravaTokens.fromJson(body);
    } catch (_) {
      throw StravaAuthException('The Strava Worker returned a bad token response.');
    }
    await tokenStore.write(tokens);
    return tokens;
  }
}
