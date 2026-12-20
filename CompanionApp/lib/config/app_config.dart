/// One place for the catalogue endpoint and app-wide constants.
class AppConfig {
  /// Swap this single setting for the real Cloudflare Worker later.
  ///
  /// Android emulator example:
  ///   flutter run --dart-define=CATALOG_BASE_URL=http://10.0.2.2:8787
  static const String catalogBaseUrl = String.fromEnvironment(
    'CATALOG_BASE_URL',
    defaultValue: 'http://localhost:8787',
  );

  static const String deviceProfile = 'dc-v1';
  static const String deviceModel = 'DualCore V1';
  static const String appVersion = '4.0.0';
  static const String publicKeyAsset = 'assets/signing_public_key.pem';
}
