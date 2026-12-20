import 'dart:async';
import 'dart:convert';

import 'package:http/http.dart' as http;

import '../models/strava_models.dart';
import 'strava_oauth.dart';
import 'strava_token_store.dart';

class StravaNotLinkedException implements Exception {
  StravaNotLinkedException() : message = 'Strava is not linked on this phone.';
  final String message;
  @override
  String toString() => message;
}

class StravaRefreshException implements Exception {
  StravaRefreshException(this.message);
  final String message;
  @override
  String toString() => message;
}

class StravaNetworkException implements Exception {
  StravaNetworkException(this.message, {this.uploadId});
  final String message;
  final String? uploadId;
  @override
  String toString() => message;
}

class StravaUploadException implements Exception {
  StravaUploadException(this.message, {this.uploadId});
  final String message;
  final String? uploadId;
  @override
  String toString() => message;
}

class StravaUploadResult {
  StravaUploadResult({required this.uploadId, required this.activityId});
  final String uploadId;
  final String activityId;
}

/// Small policy seam so the uploader can honor Wi-Fi only. The production
/// transport supplies the real network state; tests use FixedNetworkPolicy.
abstract class NetworkPolicy {
  Future<bool> onWifi();
}

class FixedNetworkPolicy implements NetworkPolicy {
  FixedNetworkPolicy({this.wifi = true});
  bool wifi;
  @override
  Future<bool> onWifi() async => wifi;
}

/// Handles token refresh and Strava uploads. Client id and secret stay in the
/// Worker; this class only sees user tokens and the public Strava upload API.
class StravaService {
  StravaService({
    required this.client,
    required this.workerBaseUrl,
    required this.apiBaseUrl,
    required this.browser,
    required this.tokenStore,
    NetworkPolicy? network,
    this.pollInterval = const Duration(milliseconds: 700),
    this.maxPollAttempts = 6,
    this.timeout = const Duration(seconds: 45),
  }) : network = network ?? FixedNetworkPolicy();

  final http.Client client;
  final String workerBaseUrl;
  final String apiBaseUrl;
  final StravaBrowser browser;
  final StravaTokenStore tokenStore;
  final NetworkPolicy network;
  final Duration pollInterval;
  final int maxPollAttempts;
  final Duration timeout;

  late final StravaOAuthService oauth = StravaOAuthService(
    client: client,
    workerBaseUrl: workerBaseUrl,
    redirectUri: Uri.parse('dualcoreconnect://strava-callback'),
    browser: browser,
    tokenStore: tokenStore,
  );

  Future<StravaTokens?> loadTokens() => tokenStore.read();

  Future<StravaTokens> connect() => oauth.connect();

  Future<void> unlink() => tokenStore.clear();

  Future<bool> onWifi() => network.onWifi();

  String get _apiBase {
    final base = apiBaseUrl.endsWith('/')
        ? apiBaseUrl.substring(0, apiBaseUrl.length - 1)
        : apiBaseUrl;
    return base;
  }

  String get _workerBase {
    final base = workerBaseUrl.endsWith('/')
        ? workerBaseUrl.substring(0, workerBaseUrl.length - 1)
        : workerBaseUrl;
    return base;
  }

  Future<StravaTokens> _refresh(StravaTokens old) async {
    http.Response response;
    try {
      response = await client
          .post(
            Uri.parse('$_workerBase/oauth/refresh'),
            headers: const {
              'content-type': 'application/json',
              'accept': 'application/json',
            },
            body: jsonEncode({'refresh_token': old.refreshToken}),
          )
          .timeout(timeout);
    } catch (_) {
      throw StravaRefreshException('Could not reach the Strava Worker to refresh the token.');
    }
    if (response.statusCode != 200) {
      throw StravaRefreshException('Strava token refresh failed. Connect Strava again.');
    }
    try {
      final body = Map<String, Object?>.from(jsonDecode(response.body) as Map);
      if ((body['refresh_token'] ?? '').toString().trim().isEmpty) {
        body['refresh_token'] = old.refreshToken;
      }
      final tokens = StravaTokens.fromJson(body);
      await tokenStore.write(tokens);
      return tokens;
    } catch (_) {
      throw StravaRefreshException('The Strava Worker returned a bad refresh response.');
    }
  }

  Future<StravaTokens> _freshTokens() async {
    final current = await tokenStore.read();
    if (current == null) throw StravaNotLinkedException();
    if (!current.needsRefresh) return current;
    return _refresh(current);
  }

  Future<StravaUploadResult> upload({
    required String logId,
    required String tcx,
    required String activityType,
    required String name,
    required String description,
    String? existingUploadId,
  }) async {
    if (existingUploadId != null && existingUploadId.isNotEmpty) {
      final tokens = await _freshTokens();
      return _pollUpload(tokens, existingUploadId);
    }
    var tokens = await _freshTokens();
    http.StreamedResponse streamed;
    try {
      final request = http.MultipartRequest('POST', Uri.parse('$_apiBase/uploads'))
        ..headers['Authorization'] = 'Bearer ${tokens.accessToken}'
        ..fields['data_type'] = 'TCX'
        ..fields['name'] = name
        ..fields['description'] = description
        ..fields['activity_type'] = activityType
        ..fields['external_id'] = logId
        ..files.add(http.MultipartFile.fromBytes(
          'file',
          utf8.encode(tcx),
          filename: '$logId.tcx',
        ));
      streamed = await client.send(request).timeout(timeout);
    } catch (_) {
      throw StravaNetworkException('Strava upload response was lost. Retry is safe.');
    }
    String body;
    try {
      body = await streamed.stream.bytesToString().timeout(timeout);
    } catch (_) {
      throw StravaNetworkException('Strava upload response was lost. Retry is safe.');
    }
    if (streamed.statusCode == 401) {
      // One refresh and retry for a token the server rejected early.
      await _refresh(tokens);
      return upload(
        logId: logId,
        tcx: tcx,
        activityType: activityType,
        name: name,
        description: description,
        existingUploadId: null,
      );
    }
    if (streamed.statusCode != 200 && streamed.statusCode != 201) {
      String? message;
      try {
        final map = Map<String, Object?>.from(jsonDecode(body) as Map);
        message = map['message']?.toString() ?? map['error']?.toString();
      } catch (_) {
        // Use the generic message below.
      }
      throw StravaUploadException(
        message ?? 'Strava refused the upload (HTTP ${streamed.statusCode}).',
      );
    }
    Map<String, Object?> json;
    try {
      json = Map<String, Object?>.from(jsonDecode(body) as Map);
    } catch (_) {
      throw StravaUploadException('Strava returned a bad upload response.');
    }
    final uploadId = (json['id_str'] ?? json['id'])?.toString().trim() ?? '';
    if (uploadId.isEmpty) {
      throw StravaUploadException('Strava did not return an upload id.');
    }
    final activityId = (json['activity_id'] ?? '').toString().trim();
    if (activityId.isNotEmpty && activityId != 'null') {
      return StravaUploadResult(uploadId: uploadId, activityId: activityId);
    }
    return _pollUpload(tokens, uploadId);
  }

  Future<StravaUploadResult> _pollUpload(
    StravaTokens tokens,
    String uploadId,
  ) async {
    for (var attempt = 0; attempt < maxPollAttempts; attempt++) {
      if (attempt > 0) await Future<void>.delayed(pollInterval);
      http.Response response;
      try {
        response = await client.get(
          Uri.parse('$_apiBase/uploads/$uploadId'),
          headers: {
            'Authorization': 'Bearer ${tokens.accessToken}',
            'accept': 'application/json',
          },
        ).timeout(timeout);
      } catch (_) {
        throw StravaNetworkException(
          'Strava upload check was lost. Retry checks the same upload.',
          uploadId: uploadId,
        );
      }
      if (response.statusCode == 401) {
        final refreshed = await _refresh(tokens);
        return _pollUpload(refreshed, uploadId);
      }
      if (response.statusCode != 200) {
        throw StravaUploadException(
          'Could not check the Strava upload (HTTP ${response.statusCode}).',
          uploadId: uploadId,
        );
      }
      Map<String, Object?> json;
      try {
        json = Map<String, Object?>.from(jsonDecode(response.body) as Map);
      } catch (_) {
        throw StravaUploadException(
          'Strava returned a bad upload status.',
          uploadId: uploadId,
        );
      }
      final error = (json['error'] ?? '').toString().trim();
      if (error.isNotEmpty && error != 'null') {
        throw StravaUploadException(error, uploadId: uploadId);
      }
      final activityId = (json['activity_id'] ?? '').toString().trim();
      if (activityId.isNotEmpty && activityId != 'null') {
        return StravaUploadResult(uploadId: uploadId, activityId: activityId);
      }
    }
    throw StravaUploadException(
      'Strava is still processing upload $uploadId. Retry checks it again.',
      uploadId: uploadId,
    );
  }
}
