import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../widgets/common.dart';
import 'activity_screen.dart';
import 'device_screen.dart';
import 'home_screen.dart';
import 'library_screen.dart';
import 'settings_screen.dart';

class AppShell extends StatefulWidget {
  const AppShell({super.key, required this.state});
  final AppState state;

  @override
  State<AppShell> createState() => _AppShellState();
}

class _AppShellState extends State<AppShell> {
  int _index = 0;

  static const _destinations = <NavigationDestination>[
    NavigationDestination(icon: Icon(Icons.home_rounded), label: 'Home'),
    NavigationDestination(
        icon: Icon(Icons.grid_view_rounded), label: 'Library'),
    NavigationDestination(
        icon: Icon(Icons.directions_run_rounded), label: 'Activity'),
    NavigationDestination(icon: Icon(Icons.watch_rounded), label: 'Device'),
    NavigationDestination(
        icon: Icon(Icons.settings_rounded), label: 'Settings'),
  ];

  static const _railDestinations = <NavigationRailDestination>[
    NavigationRailDestination(
        icon: Icon(Icons.home_rounded), label: Text('Home')),
    NavigationRailDestination(
        icon: Icon(Icons.grid_view_rounded), label: Text('Library')),
    NavigationRailDestination(
        icon: Icon(Icons.directions_run_rounded), label: Text('Activity')),
    NavigationRailDestination(
        icon: Icon(Icons.watch_rounded), label: Text('Device')),
    NavigationRailDestination(
        icon: Icon(Icons.settings_rounded), label: Text('Settings')),
  ];

  @override
  Widget build(BuildContext context) {
    final state = widget.state;
    final width = MediaQuery.sizeOf(context).width;
    final compact = width < 600;
    final veryWide = width >= 1080;

    final pages = [
      HomeScreen(state: state, onNavigate: _onNavigate),
      LibraryScreen(state: state),
      ActivityScreen(state: state),
      DeviceScreen(state: state),
      SettingsScreen(state: state),
    ];

    final body = IndexedStack(index: _index, children: pages);

    if (compact) {
      return Scaffold(
        body: SafeArea(child: body),
        bottomNavigationBar: NavigationBar(
          selectedIndex: _index,
          onDestinationSelected: _onNavigate,
          destinations: _destinations,
        ),
      );
    }

    return Scaffold(
      body: Row(
        children: [
          NavigationRail(
            selectedIndex: _index,
            onDestinationSelected: _onNavigate,
            extended: veryWide,
            labelType: veryWide
                ? NavigationRailLabelType.none
                : NavigationRailLabelType.all,
            minWidth: 78,
            leading: Padding(
              padding: EdgeInsets.fromLTRB(
                  veryWide ? 18 : 12, 14, veryWide ? 18 : 12, 18),
              child: Row(
                mainAxisSize: veryWide ? MainAxisSize.max : MainAxisSize.min,
                children: [
                  const DualCoreMark(size: 38),
                  if (veryWide) ...[
                    const SizedBox(width: 10),
                    const Text(
                      'DualCore\nConnect',
                      style: TextStyle(
                          fontWeight: FontWeight.w900,
                          height: 1.1,
                          fontSize: 15),
                    ),
                  ],
                ],
              ),
            ),
            destinations: _railDestinations,
          ),
          const VerticalDivider(width: 1),
          Expanded(child: SafeArea(child: body)),
        ],
      ),
    );
  }

  void _onNavigate(int index) {
    setState(() => _index = index);
  }
}
