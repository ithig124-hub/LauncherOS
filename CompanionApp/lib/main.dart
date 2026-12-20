import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:http/http.dart' as http;
import 'package:path_provider/path_provider.dart';

import 'app.dart';
import 'config/app_config.dart';
import 'data/app_state.dart';
import 'data/catalogue_repository.dart';
import 'data/install_service.dart';
import 'data/local_database.dart';
import 'data/simulated_watch_transport.dart';
import 'security/package_verifier.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  final database = await LocalDatabase.open();
  final publicKeyPem = await rootBundle.loadString(AppConfig.publicKeyAsset);
  final verifier = PackageVerifier(publicKeyPem);
  final client = http.Client();
  final catalogue = CatalogueRepository(
    client: client,
    database: database,
    verifier: verifier,
    baseUrl: AppConfig.catalogBaseUrl,
  );
  final transport = SimulatedWatchTransport();
  final installs = InstallService(
    client: client,
    verifier: verifier,
    transport: transport,
    tempDirectoryProvider: getTemporaryDirectory,
  );
  final state = AppState(
    database: database,
    catalogue: catalogue,
    transport: transport,
    installs: installs,
  );
  await state.init();
  runApp(CompanionApp(state: state));
}
