import 'package:flutter/material.dart';

class AppThemeSpec {
  const AppThemeSpec({
    required this.id,
    required this.label,
    required this.description,
    required this.background,
    required this.surface,
    required this.surfaceAlt,
    required this.primary,
    required this.onPrimary,
    required this.accent,
    required this.text,
    required this.muted,
    required this.border,
    required this.success,
    required this.warning,
    required this.error,
    required this.brightness,
  });

  final String id;
  final String label;
  final String description;
  final Color background;
  final Color surface;
  final Color surfaceAlt;
  final Color primary;
  final Color onPrimary;
  final Color accent;
  final Color text;
  final Color muted;
  final Color border;
  final Color success;
  final Color warning;
  final Color error;
  final Brightness brightness;
}

class AppThemes {
  static const List<AppThemeSpec> all = [
    AppThemeSpec(
      id: 'core',
      label: 'Core',
      description: 'Midnight navy, cobalt and glacier white.',
      background: Color(0xFF0A1020),
      surface: Color(0xFF111A2C),
      surfaceAlt: Color(0xFF18243A),
      primary: Color(0xFF145BFF),
      onPrimary: Color(0xFFF4F7FF),
      accent: Color(0xFF60A5FA),
      text: Color(0xFFF4F7FF),
      muted: Color(0xFF9AA8BF),
      border: Color(0xFF22314A),
      success: Color(0xFF4ADE80),
      warning: Color(0xFFFBBF24),
      error: Color(0xFFF87171),
      brightness: Brightness.dark,
    ),
    AppThemeSpec(
      id: 'pearl',
      label: 'Pearl',
      description: 'Warm off-white, soft grey and blue.',
      background: Color(0xFFF8F7F2),
      surface: Color(0xFFFFFFFF),
      surfaceAlt: Color(0xFFEDF0F4),
      primary: Color(0xFF3474CE),
      onPrimary: Color(0xFFFFFFFF),
      accent: Color(0xFF5B8FD8),
      text: Color(0xFF172033),
      muted: Color(0xFF647086),
      border: Color(0xFFDDE2E8),
      success: Color(0xFF15803D),
      warning: Color(0xFFB45309),
      error: Color(0xFFC62828),
      brightness: Brightness.light,
    ),
    AppThemeSpec(
      id: 'abyss',
      label: 'Abyss',
      description: 'True black with deep indigo and violet.',
      background: Color(0xFF000000),
      surface: Color(0xFF0F0B1A),
      surfaceAlt: Color(0xFF181329),
      primary: Color(0xFF8B5CF6),
      onPrimary: Color(0xFFFFFFFF),
      accent: Color(0xFFA78BFA),
      text: Color(0xFFF1EDFF),
      muted: Color(0xFF9B91B5),
      border: Color(0xFF2A2142),
      success: Color(0xFF4ADE80),
      warning: Color(0xFFFBBF24),
      error: Color(0xFFFB7185),
      brightness: Brightness.dark,
    ),
    AppThemeSpec(
      id: 'aurora',
      label: 'Aurora',
      description: 'Dark teal, forest teal and mint.',
      background: Color(0xFF0C2025),
      surface: Color(0xFF103036),
      surfaceAlt: Color(0xFF17675F),
      primary: Color(0xFF77F5BA),
      onPrimary: Color(0xFF06281F),
      accent: Color(0xFF4FD1C5),
      text: Color(0xFFEFFFF8),
      muted: Color(0xFF9ABDB6),
      border: Color(0xFF1E4F4C),
      success: Color(0xFF77F5BA),
      warning: Color(0xFFF6C177),
      error: Color(0xFFFF7A90),
      brightness: Brightness.dark,
    ),
    AppThemeSpec(
      id: 'ember',
      label: 'Ember',
      description: 'Graphite, copper and orange.',
      background: Color(0xFF171717),
      surface: Color(0xFF202020),
      surfaceAlt: Color(0xFF5E3925),
      primary: Color(0xFFF58A38),
      onPrimary: Color(0xFF2B1406),
      accent: Color(0xFFFFB070),
      text: Color(0xFFF7F2EC),
      muted: Color(0xFFB8A99C),
      border: Color(0xFF3A2C24),
      success: Color(0xFF6EE7A8),
      warning: Color(0xFFFBBF24),
      error: Color(0xFFFF7A7A),
      brightness: Brightness.dark,
    ),
    AppThemeSpec(
      id: 'glacier',
      label: 'Glacier',
      description: 'Ice white, frosted blue and cool blue.',
      background: Color(0xFFF1F8FF),
      surface: Color(0xFFFFFFFF),
      surfaceAlt: Color(0xFFDCEEFB),
      primary: Color(0xFF4086BC),
      onPrimary: Color(0xFFFFFFFF),
      accent: Color(0xFF6FB3DD),
      text: Color(0xFF12293A),
      muted: Color(0xFF5C7487),
      border: Color(0xFFB8DDF1),
      success: Color(0xFF157A55),
      warning: Color(0xFF9A6700),
      error: Color(0xFFC0392B),
      brightness: Brightness.light,
    ),
    AppThemeSpec(
      id: 'atlas',
      label: 'Atlas',
      description: 'Sandstone, olive and charcoal.',
      background: Color(0xFFE5D5B5),
      surface: Color(0xFFF3E9D2),
      surfaceAlt: Color(0xFFD7C49D),
      primary: Color(0xFF5F6844),
      onPrimary: Color(0xFFFAF7ED),
      accent: Color(0xFF8A9468),
      text: Color(0xFF2F3329),
      muted: Color(0xFF646A58),
      border: Color(0xFFC4B38D),
      success: Color(0xFF3F6B3A),
      warning: Color(0xFF9A5B13),
      error: Color(0xFFA3392E),
      brightness: Brightness.light,
    ),
    AppThemeSpec(
      id: 'terminal',
      label: 'Terminal',
      description: 'Near-black green with phosphor labels.',
      background: Color(0xFF07110C),
      surface: Color(0xFF0B1B13),
      surfaceAlt: Color(0xFF163D28),
      primary: Color(0xFF52FF91),
      onPrimary: Color(0xFF04200F),
      accent: Color(0xFF7BFFAB),
      text: Color(0xFFDDFFE9),
      muted: Color(0xFF8FB9A0),
      border: Color(0xFF1E4A32),
      success: Color(0xFF52FF91),
      warning: Color(0xFFE8D44D),
      error: Color(0xFFFF6B6B),
      brightness: Brightness.dark,
    ),
    AppThemeSpec(
      id: 'royal',
      label: 'Royal',
      description: 'Plum, burgundy and muted gold.',
      background: Color(0xFF200E20),
      surface: Color(0xFF2E142B),
      surfaceAlt: Color(0xFF621D38),
      primary: Color(0xFFD7B477),
      onPrimary: Color(0xFF2B1B04),
      accent: Color(0xFFE5C998),
      text: Color(0xFFFFF5EA),
      muted: Color(0xFFC3AEBB),
      border: Color(0xFF4D2742),
      success: Color(0xFF8CE0A8),
      warning: Color(0xFFE9C46A),
      error: Color(0xFFFF7E8A),
      brightness: Brightness.dark,
    ),
    AppThemeSpec(
      id: 'nova',
      label: 'Nova',
      description: 'Space black with violet and electric pink.',
      background: Color(0xFF0D0920),
      surface: Color(0xFF17102F),
      surfaceAlt: Color(0xFF2B1755),
      primary: Color(0xFFFA60CD),
      onPrimary: Color(0xFF2A0020),
      accent: Color(0xFFA78BFA),
      text: Color(0xFFFCEBFF),
      muted: Color(0xFFB6A4D6),
      border: Color(0xFF38245E),
      success: Color(0xFF6EE7B7),
      warning: Color(0xFFFACC15),
      error: Color(0xFFFF7597),
      brightness: Brightness.dark,
    ),
  ];

  static AppThemeSpec byId(String id) {
    return all.firstWhere((t) => t.id == id, orElse: () => all.first);
  }

  static ThemeData buildTheme(AppThemeSpec s) {
    final scheme = ColorScheme(
      brightness: s.brightness,
      primary: s.primary,
      onPrimary: s.onPrimary,
      secondary: s.accent,
      onSecondary: s.brightness == Brightness.dark
          ? const Color(0xFF07111F)
          : Colors.white,
      error: s.error,
      onError: Colors.white,
      surface: s.surface,
      onSurface: s.text,
    );
    final base = ThemeData(brightness: s.brightness, useMaterial3: true);

    return base.copyWith(
      scaffoldBackgroundColor: s.background,
      colorScheme: scheme,
      dividerColor: s.border,
      appBarTheme: AppBarTheme(
        backgroundColor: s.background,
        foregroundColor: s.text,
        elevation: 0,
        surfaceTintColor: Colors.transparent,
        centerTitle: false,
      ),
      cardTheme: CardTheme(
        color: s.surface,
        elevation: 0,
        margin: EdgeInsets.zero,
        surfaceTintColor: Colors.transparent,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(20),
          side: BorderSide(color: s.border),
        ),
      ),
      dialogTheme: DialogTheme(
        backgroundColor: s.surface,
        surfaceTintColor: Colors.transparent,
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(24)),
      ),
      bottomSheetTheme: BottomSheetThemeData(
        backgroundColor: s.surface,
        surfaceTintColor: Colors.transparent,
        shape: const RoundedRectangleBorder(
          borderRadius: BorderRadius.vertical(top: Radius.circular(26)),
        ),
      ),
      inputDecorationTheme: InputDecorationTheme(
        filled: true,
        fillColor: s.surface,
        labelStyle: TextStyle(color: s.muted),
        hintStyle: TextStyle(color: s.muted),
        border: OutlineInputBorder(
          borderRadius: BorderRadius.circular(14),
          borderSide: BorderSide(color: s.border),
        ),
        enabledBorder: OutlineInputBorder(
          borderRadius: BorderRadius.circular(14),
          borderSide: BorderSide(color: s.border),
        ),
        focusedBorder: OutlineInputBorder(
          borderRadius: BorderRadius.circular(14),
          borderSide: BorderSide(color: s.primary, width: 1.5),
        ),
      ),
      filledButtonTheme: FilledButtonThemeData(
        style: FilledButton.styleFrom(
          backgroundColor: s.primary,
          foregroundColor: s.onPrimary,
          minimumSize: const Size(44, 44),
          padding: const EdgeInsets.symmetric(horizontal: 18, vertical: 12),
          shape:
              RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
          textStyle: const TextStyle(fontWeight: FontWeight.w700),
        ),
      ),
      outlinedButtonTheme: OutlinedButtonThemeData(
        style: OutlinedButton.styleFrom(
          foregroundColor: s.text,
          minimumSize: const Size(44, 44),
          padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 12),
          side: BorderSide(color: s.border),
          shape:
              RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
          textStyle: const TextStyle(fontWeight: FontWeight.w600),
        ),
      ),
      textButtonTheme: TextButtonThemeData(
        style: TextButton.styleFrom(foregroundColor: s.primary),
      ),
      chipTheme: ChipThemeData(
        backgroundColor: s.surfaceAlt,
        selectedColor: s.primary.withOpacity(0.22),
        labelStyle: TextStyle(color: s.text, fontWeight: FontWeight.w600),
        secondaryLabelStyle: TextStyle(color: s.text),
        side: BorderSide(color: s.border),
        shape: const StadiumBorder(),
        padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      ),
      navigationBarTheme: NavigationBarThemeData(
        backgroundColor: s.surface,
        indicatorColor: s.primary.withOpacity(0.20),
        height: 68,
        labelTextStyle: WidgetStatePropertyAll(
          TextStyle(color: s.text, fontSize: 11, fontWeight: FontWeight.w600),
        ),
        iconTheme: WidgetStateProperty.resolveWith((states) {
          return IconThemeData(
            color: states.contains(WidgetState.selected) ? s.primary : s.muted,
          );
        }),
      ),
      navigationRailTheme: NavigationRailThemeData(
        backgroundColor: s.surface,
        indicatorColor: s.primary.withOpacity(0.20),
        selectedIconTheme: IconThemeData(color: s.primary),
        selectedLabelTextStyle:
            TextStyle(color: s.text, fontWeight: FontWeight.w700),
        unselectedLabelTextStyle: TextStyle(color: s.muted),
        unselectedIconTheme: IconThemeData(color: s.muted),
      ),
      snackBarTheme: SnackBarThemeData(
        backgroundColor: s.surfaceAlt,
        contentTextStyle: TextStyle(color: s.text),
        behavior: SnackBarBehavior.floating,
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
      ),
      textTheme: base.textTheme.apply(bodyColor: s.text, displayColor: s.text),
    );
  }
}
