import '../config/app_config.dart';

class CatalogueEntry {
  CatalogueEntry({
    required this.id,
    required this.name,
    required this.version,
    required this.channel,
    required this.published,
    required this.deviceProfiles,
    required this.artifact,
    required this.artifactName,
    required this.sha256,
    required this.sizeBytes,
    required this.minLauncher,
    required this.category,
    required this.description,
    required this.releaseNotes,
    required this.features,
    required this.requirements,
    required this.permissions,
    required this.downloadUrl,
    required this.bundledInV2,
    required this.raw,
  });

  final String id;
  final String name;
  final String version;
  final String channel;
  final bool published;
  final List<String> deviceProfiles;
  final String artifact;
  final String artifactName;
  final String sha256;
  final int sizeBytes;
  final String minLauncher;
  final String category;
  final String description;
  final String releaseNotes;
  final List<String> features;
  final List<String> requirements;
  final List<String> permissions;
  final String downloadUrl;
  final bool bundledInV2;

  /// The exact API object, without the resolved download URL.
  final Map<String, dynamic> raw;

  bool isCompatible(String profile) => deviceProfiles.contains(profile);

  String get categoryLabel {
    switch (category) {
      case 'sport':
        return 'Sport';
      case 'reading':
        return 'Reading';
      case 'productivity':
        return 'Productivity';
      case 'fitness':
        return 'Fitness';
      case 'games':
        return 'Games';
      case 'explore':
        return 'Explore';
      case 'media':
        return 'Media';
      case 'field':
        return 'Field';
      case 'navigation':
        return 'Navigation';
      case 'utilities':
        return 'Utilities';
      case 'lifestyle':
        return 'Lifestyle';
      default:
        return 'Other';
    }
  }

  factory CatalogueEntry.fromJson(
    Map<String, dynamic> json, {
    required String baseUrl,
  }) {
    String str(String key, [String fallback = '']) =>
        (json[key] ?? fallback).toString();
    List<String> strings(String key) => (json[key] as List? ?? const [])
        .map((e) => e.toString())
        .toList(growable: false);

    final rawUrl = str('download_url');
    final resolved = rawUrl.isEmpty
        ? ''
        : (rawUrl.startsWith('http')
            ? rawUrl
            : Uri.parse(baseUrl).resolve(rawUrl).toString());

    return CatalogueEntry(
      id: str('id'),
      name: str('name'),
      version: str('version'),
      channel: str('channel'),
      published: json['published'] == true,
      deviceProfiles: strings('device_profiles'),
      artifact: str('artifact'),
      artifactName: str('artifact_name'),
      sha256: str('sha256').toLowerCase(),
      sizeBytes: (json['size_bytes'] as num?)?.toInt() ?? 0,
      minLauncher: str('min_launcher', '1.0.0'),
      category: str('category', 'other'),
      description: str('description'),
      releaseNotes: str('release_notes'),
      features: strings('features'),
      requirements: strings('requirements'),
      permissions: strings('permissions'),
      downloadUrl: resolved,
      bundledInV2: json['bundled_in_v2'] == true,
      raw: Map<String, dynamic>.from(json),
    );
  }

  bool get isStable => channel == 'stable' && published;

  bool get isBucketSourced => raw['source'] == 'dualcore-bucket';

  String get verificationLabel => isBucketSourced
      ? 'Bucket manifest · SHA-256 checked'
      : 'Verified Ed25519 metadata';

  bool get supportsV1 => isCompatible(AppConfig.deviceProfile);

  /// The raw object without fields that are not part of the signed metadata.
  Map<String, dynamic> get signableJson {
    final copy = Map<String, dynamic>.from(raw);
    copy.remove('signature');
    copy.remove('download_url');
    return copy;
  }
}
