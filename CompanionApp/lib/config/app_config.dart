/// One place for the catalogue endpoint, Strava Worker endpoint and app-wide
/// constants. No Strava client id or secret is stored in the app.
class AppConfig {
  /// Swap this single setting for the real Cloudflare Worker later.
  ///
  /// Android emulator example:
  ///   flutter run --dart-define=CATALOG_BASE_URL=http://10.0.2.2:8787
  static const String catalogBaseUrl = String.fromEnvironment(
    'CATALOG_BASE_URL',
    defaultValue: 'http://localhost:8787',
  );

  /// One setting for the Strava Worker. The Worker owns the client id and
  /// client secret and swaps the OAuth code for tokens.
  static const String stravaWorkerUrl = String.fromEnvironment(
    'STRAVA_WORKER_URL',
    defaultValue: 'http://localhost:8788',
  );

  /// Callback URI registered for this app for Strava OAuth PKCE.
  static const String stravaRedirectUri = 'dualcoreconnect://strava-callback';

  /// Local fake server uses the same origin for the Worker stub and fake
  /// Strava API. A deployed Worker uses the real Strava API.
  static String stravaApiBaseUrlFor(String workerUrl) {
    final base = workerUrl.endsWith('/')
        ? workerUrl.substring(0, workerUrl.length - 1)
        : workerUrl;
    final host = Uri.tryParse(base)?.host ?? '';
    if (host == 'localhost' || host == '127.0.0.1' || host == '10.0.2.2') {
      return '$base/api/v3';
    }
    return 'https://www.strava.com/api/v3';
  }

  static const String deviceProfile = 'dc-v1';
  static const String deviceModel = 'DualCore V1';
  static const String appVersion = '4.0.0';
  static const String publicKeyAsset = 'assets/signing_public_key.pem';
}
