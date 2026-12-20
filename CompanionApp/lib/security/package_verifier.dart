import 'dart:convert';

import 'package:crypto/crypto.dart';
import 'package:cryptography/cryptography.dart';

String canonicalJson(Object? value) {
  if (value is Map) {
    final keys = value.keys.map((k) => k.toString()).toList()..sort();
    final out = StringBuffer('{');
    for (var i = 0; i < keys.length; i++) {
      if (i > 0) out.write(',');
      out.write(jsonEncode(keys[i]));
      out.write(':');
      out.write(canonicalJson(value[keys[i]]));
    }
    out.write('}');
    return out.toString();
  }
  if (value is List) {
    return '[${value.map(canonicalJson).join(',')}]';
  }
  return jsonEncode(value);
}

String sha256Hex(List<int> bytes) => sha256.convert(bytes).toString();

class PackageVerifier {
  PackageVerifier(String publicKeyPem)
      : _publicKey = SimplePublicKey(
          _rawEd25519FromPem(publicKeyPem),
          type: KeyPairType.ed25519,
        );

  final SimplePublicKey _publicKey;

  static List<int> _rawEd25519FromPem(String pem) {
    final lines = pem
        .split('\n')
        .map((line) => line.trim())
        .where((line) => line.isNotEmpty && !line.startsWith('-----'))
        .join();
    final der = base64Decode(lines);
    // Ed25519 SubjectPublicKeyInfo ends with the 32-byte public key.
    if (der.length < 32) {
      throw const FormatException('Public key is too short.');
    }
    return der.sublist(der.length - 32);
  }

  /// Verifies the signature over the raw catalogue object, without the
  /// signature itself and without the server-resolved download URL.
  Future<bool> verifyRawEntry(Map<String, dynamic> raw) async {
    final signatureValue = raw['signature'];
    if (signatureValue is! String || signatureValue.isEmpty) return false;
    final unsigned = Map<String, dynamic>.from(raw)
      ..remove('signature')
      ..remove('download_url');
    final message = utf8.encode(canonicalJson(unsigned));
    try {
      final signature = Signature(
        base64Decode(signatureValue),
        publicKey: _publicKey,
      );
      return await Ed25519().verify(message, signature: signature);
    } catch (_) {
      return false;
    }
  }
}
