import 'package:flutter/material.dart';

import 'data/app_state.dart';
import 'screens/app_shell.dart';
import 'theme/app_themes.dart';

class CompanionApp extends StatelessWidget {
  const CompanionApp({super.key, required this.state});
  final AppState state;

  @override
  Widget build(BuildContext context) {
    return AnimatedBuilder(
      animation: state,
      builder: (context, _) {
        final spec = AppThemes.byId(state.themeId);
        return MaterialApp(
          title: 'DualCore Connect',
          debugShowCheckedModeBanner: false,
          theme: AppThemes.buildTheme(spec),
          themeMode: ThemeMode.light,
          home: AppShell(state: state),
        );
      },
    );
  }
}
