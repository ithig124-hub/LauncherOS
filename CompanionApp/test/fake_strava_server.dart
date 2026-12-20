import 'dart:convert';
import 'dart:io';

import 'package:crypto/crypto.dart';
import 'package:dualcore_connect/data/strava_oauth.dart';
import 'package:http/http.dart' as http;

class FakeUpload {
  FakeUpload({
    required this.id,
    required this.externalId,
    required this.name,
    required this.activityType,
    required this.description,
    required this.tcx,
  });
  final int id;
  final String externalId;
  final String name;
  final String activityType;
  final String description;
  final String tcx;
  int? activityId;
}

class FakeActivity {
  FakeActivity({
    required this.id,
    required this.externalId,
    required this.name,
    required this.activityType,
    required this.tcx,
  });
  final int id;
  final String externalId;
  final String name;
  final String activityType;
  final String tcx;
}

/// A real local HTTP fake of the Worker stub and Strava OAuth/upload API.
/// Test credentials are fake only. No real Strava secret is used.
class FakeStravaServer {
  HttpServer? _server;
  int port = 0;
  final Map<String, String> _claims = {};
  final Set<String> _accessTokens = {};
  final Map<int, FakeUpload> uploads = {};
  final Map<String, int> _uploadByExternalId = {};
  final Map<int, FakeActivity> activities = {};
  int uploadPosts = 0;
  int tokenExchanges = 0;
  int refreshCalls = 0;
  int _nextUpload = 500;
  int _nextActivity = 900001;
  int _nextToken = 1;

  String get baseUrl => 'http://127.0.0.1:$port';
  String get apiBaseUrl => '$baseUrl/api/v3';

  Future<void> start() async {
    _server = await HttpServer.bind(InternetAddress.loopbackIPv4, 0);
    port = _server!.port;
    _server!.listen(_handle);
  }

  Future<void> close() async {
    await _server?.close(force: true);
  }

  static String _s256(String verifier) =>
      base64UrlEncode(sha256.convert(utf8.encode(verifier)).bytes)
          .replaceAll('=', '');

  Map<String, Object?> _issueTokens(String refreshToken) {
    final n = _nextToken++;
    final access = 'fake-access-$n';
    _accessTokens.add(access);
    return {
      'token_type': 'Bearer',
      'access_token': access,
      'refresh_token': refreshToken,
      'expires_at': DateTime.now().toUtc().millisecondsSinceEpoch ~/ 1000 + 21600,
      'athlete': {'id': 12345},
    };
  }

  void _redirect(HttpRequest request, String location) {
    request.response.statusCode = HttpStatus.found;
    request.response.headers.set(HttpHeaders.locationHeader, location);
    request.response.close();
  }

  void _json(HttpRequest request, int status, Object value) {
    final body = jsonEncode(value);
    request.response.statusCode = status;
    request.response.headers.contentType = ContentType.json;
    request.response.headers.set(HttpHeaders.cacheControlHeader, 'no-store');
    request.response.write(body);
    request.response.close();
  }

  static String _partAfterHeader(String raw, String headerNeedle) {
    final header = raw.indexOf(headerNeedle);
    if (header < 0) return '';
    var start = raw.indexOf('\r\n\r\n', header);
    var sepLen = 4;
    if (start < 0) {
      start = raw.indexOf('\n\n', header);
      sepLen = 2;
    }
    if (start < 0) return '';
    start += sepLen;
    final end = raw.indexOf('\r\n--', start);
    final fallbackEnd = raw.indexOf('\n--', start);
    var stop = end >= 0 ? end : fallbackEnd;
    if (stop < 0) stop = raw.length;
    return raw.substring(start, stop);
  }

  static String _field(String raw, String name) =>
      _partAfterHeader(raw, 'name="$name"');

  static String _fileContent(String raw) =>
      _partAfterHeader(raw, 'filename="');

  bool _authorized(HttpRequest request) {
    final header = request.headers.value(HttpHeaders.authorizationHeader) ?? '';
    if (!header.startsWith('Bearer ')) return false;
    return _accessTokens.contains(header.substring(7).trim());
  }

  Future<void> _handle(HttpRequest request) async {
    final uri = request.uri;
    final path = uri.path;
    try {
      if (request.method == 'GET' && path == '/health') {
        _json(request, 200, {'ok': true, 'fake': true});
        return;
      }
      if (request.method == 'GET' && path == '/oauth/start') {
        final redirect = uri.queryParameters['redirect_uri'] ?? '';
        final state = uri.queryParameters['state'] ?? '';
        final challenge = uri.queryParameters['code_challenge'] ?? '';
        if (redirect != 'dualcoreconnect://strava-callback' ||
            state.isEmpty ||
            challenge.isEmpty ||
            uri.queryParameters['code_challenge_method'] != 'S256') {
          _json(request, 400, {'error': 'bad_oauth_start'});
          return;
        }
        final authorize = Uri.parse('$baseUrl/fake-strava/authorize').replace(
          queryParameters: {
            'client_id': 'fake-strava-client-id',
            'redirect_uri': redirect,
            'state': state,
            'code_challenge': challenge,
            'response_type': 'code',
            'scope': 'activity:write',
          },
        );
        _redirect(request, authorize.toString());
        return;
      }
      if (request.method == 'GET' && path == '/fake-strava/authorize') {
        final q = uri.queryParameters;
        final redirect = q['redirect_uri'] ?? '';
        final state = q['state'] ?? '';
        final challenge = q['code_challenge'] ?? '';
        if (redirect != 'dualcoreconnect://strava-callback' ||
            challenge.isEmpty) {
          _json(request, 400, {'error': 'bad_authorize'});
          return;
        }
        final code = 'fake-code-${_claims.length + 1}';
        _claims[code] = challenge;
        final callback = Uri.parse(redirect).replace(queryParameters: {
          'code': code,
          'state': state,
        });
        _redirect(request, callback.toString());
        return;
      }
      if (request.method == 'POST' && path == '/oauth/token') {
        tokenExchanges++;
        final body = Map<String, Object?>.from(
          jsonDecode(await utf8.decoder.bind(request).join()) as Map,
        );
        final code = (body['code'] ?? '').toString();
        final challenge = _claims[code];
        final verifier = (body['code_verifier'] ?? '').toString();
        if (challenge == null ||
            verifier.isEmpty ||
            _s256(verifier) != challenge ||
            body['redirect_uri'] != 'dualcoreconnect://strava-callback') {
          _json(request, 400, {'error': 'invalid_grant'});
          return;
        }
        _claims.remove(code);
        _json(request, 200, _issueTokens('fake-refresh-1'));
        return;
      }
      if (request.method == 'POST' && path == '/oauth/refresh') {
        refreshCalls++;
        final body = Map<String, Object?>.from(
          jsonDecode(await utf8.decoder.bind(request).join()) as Map,
        );
        final refresh = (body['refresh_token'] ?? '').toString();
        if (refresh.isEmpty || refresh.startsWith('invalid')) {
          _json(request, 400, {'error': 'invalid_grant'});
          return;
        }
        _json(request, 200, _issueTokens(refresh));
        return;
      }
      if (request.method == 'POST' && path == '/api/v3/uploads') {
        if (!_authorized(request)) {
          _json(request, 401, {'message': 'Authorization Error'});
          return;
        }
        uploadPosts++;
        final raw = await utf8.decoder.bind(request).join();
        final externalId = _field(raw, 'external_id');
        if (externalId.isEmpty) {
          _json(request, 400, {'message': 'external_id is required'});
          return;
        }
        FakeUpload? upload;
        final existingId = _uploadByExternalId[externalId];
        if (existingId != null) upload = uploads[existingId];
        if (upload == null) {
          final id = _nextUpload++;
          upload = FakeUpload(
            id: id,
            externalId: externalId,
            name: _field(raw, 'name'),
            activityType: _field(raw, 'activity_type'),
            description: _field(raw, 'description'),
            tcx: _fileContent(raw),
          );
          uploads[id] = upload;
          _uploadByExternalId[externalId] = id;
        }
        _json(request, 201, {
          'id': upload.id,
          'id_str': upload.id.toString(),
          'external_id': upload.externalId,
          'status': upload.activityId == null
              ? 'Your activity is still being processed.'
              : 'Your activity is ready.',
          'activity_id': upload.activityId,
          'error': null,
        });
        return;
      }
      final uploadMatch = RegExp(r'^/api/v3/uploads/([^/]+)$').firstMatch(path);
      if (request.method == 'GET' && uploadMatch != null) {
        if (!_authorized(request)) {
          _json(request, 401, {'message': 'Authorization Error'});
          return;
        }
        final upload = uploads[int.tryParse(uploadMatch.group(1)!)];
        if (upload == null) {
          _json(request, 404, {'message': 'Upload not found'});
          return;
        }
        if (upload.activityId == null) {
          final activityId = _nextActivity++;
          upload.activityId = activityId;
          activities[activityId] = FakeActivity(
            id: activityId,
            externalId: upload.externalId,
            name: upload.name,
            activityType: upload.activityType,
            tcx: upload.tcx,
          );
        }
        _json(request, 200, {
          'id': upload.id,
          'id_str': upload.id.toString(),
          'external_id': upload.externalId,
          'status': 'Your activity is ready.',
          'activity_id': upload.activityId,
          'error': null,
        });
        return;
      }
      _json(request, 404, {'error': 'not_found'});
    } catch (_) {
      _json(request, 500, {'error': 'fake_server_error'});
    }
  }
}

/// Fake system browser that follows the Worker start redirect and the fake
/// Strava authorize redirect, then returns the app callback URI.
class FakeStravaBrowser implements StravaBrowser {
  FakeStravaBrowser(this.client);
  final http.Client client;
  Uri? lastAuthorizationUrl;
  Uri? lastStravaAuthorizeUrl;

  @override
  Future<Uri> authorize(
    Uri authorizationUrl, {
    required Uri callbackUri,
    required Duration timeout,
  }) async {
    lastAuthorizationUrl = authorizationUrl;
    // Follow both redirects manually so the custom-scheme callback is read as
    // data and returned to the app layer instead of opened by the test client.
    final startReq = http.Request('GET', authorizationUrl)..followRedirects = false;
    final startResp = await client.send(startReq);
    final workerLocation = startResp.headers['location'];
    if (workerLocation == null || !workerLocation.startsWith('http')) {
      throw StateError('Worker did not redirect to fake Strava.');
    }
    final stravaUrl = Uri.parse(workerLocation);
    lastStravaAuthorizeUrl = stravaUrl;
    final authReq = http.Request('GET', stravaUrl)..followRedirects = false;
    final authResp = await client.send(authReq);
    final callbackLocation = authResp.headers['location'];
    if (callbackLocation == null) {
      throw StateError('Fake Strava did not redirect to the app callback.');
    }
    return Uri.parse(callbackLocation);
  }
}

/// Drops the first upload response after the fake server has accepted it.
/// Retry then uses the same session log_id, so the server must dedupe.
class DropFirstUploadResponseClient extends http.BaseClient {
  DropFirstUploadResponseClient(this.inner);
  final http.Client inner;
  bool dropped = false;

  @override
  Future<http.StreamedResponse> send(http.BaseRequest request) async {
    if (!dropped &&
        request.method == 'POST' &&
        request.url.path.endsWith('/api/v3/uploads')) {
      dropped = true;
      final response = await inner.send(request);
      await response.stream.drain<void>();
      throw http.ClientException('Simulated lost upload response');
    }
    return inner.send(request);
  }
}
