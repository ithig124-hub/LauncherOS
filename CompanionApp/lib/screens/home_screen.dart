import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';
import 'install_queue_screen.dart';

class HomeScreen extends StatelessWidget {
  const HomeScreen({super.key, required this.state, required this.onNavigate});

  final AppState state;
  final ValueChanged<int> onNavigate;

  @override
  Widget build(BuildContext context) {
    return StateView(
      state: state,
      builder: (context) {
        final theme = Theme.of(context);
        final spec = AppThemes.byId(state.themeId);
        final device = state.device;
        final updates = state.availableUpdates.length;
        final activeJobs = state.activeJobs;
        return RefreshIndicator(
          onRefresh: state.refreshLibrary,
          child: ListView(
            physics: const AlwaysScrollableScrollPhysics(),
            padding: const EdgeInsets.only(bottom: 28),
            children: [
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 18, 20, 8),
                child: Row(
                  children: [
                    const DualCoreMark(size: 44),
                    const SizedBox(width: 12),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            'DualCore Connect',
                            style: theme.textTheme.titleLarge?.copyWith(
                              fontWeight: FontWeight.w900,
                              letterSpacing: -0.4,
                            ),
                          ),
                          Text(
                            'Companion for DualCore V1',
                            style: theme.textTheme.bodySmall?.copyWith(
                              color:
                                  theme.colorScheme.onSurface.withOpacity(0.6),
                            ),
                          ),
                        ],
                      ),
                    ),
                    AppAvatar(name: state.profileName),
                  ],
                ),
              ),
              if (state.offline)
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 4, 20, 8),
                  child: SectionCard(
                    padding: const EdgeInsets.all(12),
                    margin: EdgeInsets.zero,
                    child: Row(
                      children: [
                        Icon(Icons.cloud_off_rounded,
                            color: spec.warning, size: 20),
                        const SizedBox(width: 10),
                        Expanded(
                          child: Text(
                            state.catalogueWarning ??
                                'Offline. Showing cached data.',
                            style: theme.textTheme.bodySmall,
                          ),
                        ),
                        TextButton(
                          onPressed:
                              state.refreshing ? null : state.refreshLibrary,
                          child: const Text('Retry'),
                        ),
                      ],
                    ),
                  ),
                ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 8, 20, 0),
                child: _DeviceHero(state: state),
              ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      'Quick actions',
                      style: theme.textTheme.titleMedium
                          ?.copyWith(fontWeight: FontWeight.w800),
                    ),
                    const SizedBox(height: 10),
                    GridView.count(
                      crossAxisCount: 2,
                      shrinkWrap: true,
                      physics: const NeverScrollableScrollPhysics(),
                      mainAxisSpacing: 10,
                      crossAxisSpacing: 10,
                      childAspectRatio: 2.15,
                      children: [
                        _QuickAction(
                          icon: Icons.grid_view_rounded,
                          title: 'Software library',
                          subtitle: '${state.library.length} stable releases',
                          color: spec.primary,
                          onTap: () => onNavigate(1),
                        ),
                        _QuickAction(
                          icon: Icons.download_rounded,
                          title: 'Install queue',
                          subtitle: activeJobs.isEmpty
                              ? 'No active installs'
                              : '${activeJobs.length} active',
                          color: spec.accent,
                          onTap: () => openScreen(
                              context, InstallQueueScreen(state: state)),
                        ),
                        _QuickAction(
                          icon: Icons.watch_rounded,
                          title: 'My device',
                          subtitle: device?.activeOsName ?? 'Not connected',
                          color: spec.success,
                          onTap: () => onNavigate(3),
                        ),
                        _QuickAction(
                          icon: Icons.directions_run_rounded,
                          title: 'Activity',
                          subtitle: '${state.sessions.length} sessions',
                          color: spec.success,
                          onTap: () => onNavigate(2),
                        ),
                      ],
                    ),
                  ],
                ),
              ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 16, 20, 0),
                child: SectionCard(
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Row(
                        children: [
                          Icon(Icons.system_update_rounded, color: spec.accent),
                          const SizedBox(width: 10),
                          Expanded(
                            child: Text(
                              'Update status',
                              style: theme.textTheme.titleMedium
                                  ?.copyWith(fontWeight: FontWeight.w800),
                            ),
                          ),
                          StatusPill(
                            label: updates == 0
                                ? 'Up to date'
                                : '$updates available',
                            color: updates == 0 ? spec.success : spec.warning,
                          ),
                        ],
                      ),
                      const SizedBox(height: 10),
                      Text(
                        updates == 0
                            ? 'Installed systems match the stable catalogue.'
                            : '$updates installed system${updates == 1 ? '' : 's'} can be updated from the library.',
                        style: theme.textTheme.bodyMedium?.copyWith(
                          color: theme.colorScheme.onSurface.withOpacity(0.72),
                        ),
                      ),
                      const SizedBox(height: 12),
                      Row(
                        children: [
                          FilledButton.tonal(
                            onPressed: () => onNavigate(1),
                            child: const Text('Open library'),
                          ),
                          const SizedBox(width: 10),
                          OutlinedButton(
                            onPressed: () => openScreen(
                                context, InstallQueueScreen(state: state)),
                            child: const Text('View queue'),
                          ),
                        ],
                      ),
                    ],
                  ),
                ),
              ),
              if (state.pending.isNotEmpty)
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 4, 20, 0),
                  child: SectionCard(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Row(
                          children: [
                            Icon(Icons.phone_android_rounded,
                                color: spec.accent),
                            const SizedBox(width: 10),
                            Text(
                              'From DualCore Connect',
                              style: theme.textTheme.titleMedium
                                  ?.copyWith(fontWeight: FontWeight.w800),
                            ),
                          ],
                        ),
                        const SizedBox(height: 8),
                        Text(
                          '${state.pending.length} request${state.pending.length == 1 ? '' : 's'} mapped to LauncherOS.',
                          style: theme.textTheme.bodySmall,
                        ),
                        const SizedBox(height: 8),
                        ...state.pending.map(
                          (p) => Padding(
                            padding: const EdgeInsets.only(top: 4),
                            child: Row(
                              children: [
                                Expanded(child: Text('${p.name} ${p.version}')),
                                StatusPill(
                                  label: p.state.name,
                                  color: p.state.name == 'failed'
                                      ? spec.error
                                      : spec.accent,
                                ),
                              ],
                            ),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
                child: Row(
                  children: [
                    Icon(Icons.sync_rounded,
                        size: 15,
                        color: theme.colorScheme.onSurface.withOpacity(0.45)),
                    const SizedBox(width: 6),
                    Expanded(
                      child: Text(
                        'Last sync ${formatDateTime(device?.lastSyncUtc)} · Catalogue ${formatDateTime(state.catalogueFetchedAt)}',
                        style: theme.textTheme.bodySmall?.copyWith(
                          color: theme.colorScheme.onSurface.withOpacity(0.5),
                        ),
                      ),
                    ),
                  ],
                ),
              ),
            ],
          ),
        );
      },
    );
  }
}

class _DeviceHero extends StatelessWidget {
  const _DeviceHero({required this.state});
  final AppState state;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    final device = state.device;
    if (device == null) {
      return const SectionCard(
          child: Center(child: CircularProgressIndicator()));
    }
    final storageFraction = device.storageTotalBytes == 0
        ? 0.0
        : (device.storageUsedBytes / device.storageTotalBytes).clamp(0.0, 1.0);
    final details = Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Row(
          children: [
            Expanded(
              child: Text(
                device.model,
                style: theme.textTheme.titleLarge
                    ?.copyWith(fontWeight: FontWeight.w900),
              ),
            ),
            if (device.simulated)
              StatusPill(label: 'Simulated watch', color: spec.warning),
          ],
        ),
        const SizedBox(height: 4),
        Text(
          device.name,
          style: theme.textTheme.bodySmall?.copyWith(
            color: theme.colorScheme.onSurface.withOpacity(0.6),
          ),
        ),
        const SizedBox(height: 14),
        Row(
          children: [
            _Metric(
              icon: Icons.layers_rounded,
              label: 'Active OS',
              value: device.activeOsName,
              color: spec.accent,
            ),
            const SizedBox(width: 12),
            _Metric(
              icon: Icons.battery_charging_full_rounded,
              label: 'Battery',
              value: '${device.batteryPercent}%',
              color: device.batteryPercent < 20 ? spec.error : spec.success,
            ),
          ],
        ),
        const SizedBox(height: 12),
        Row(
          children: [
            Icon(
              device.connected
                  ? Icons.wifi_tethering_rounded
                  : Icons.wifi_off_rounded,
              size: 16,
              color: device.connected ? spec.success : spec.error,
            ),
            const SizedBox(width: 6),
            Text(
              device.connected ? 'Connected' : 'Disconnected',
              style: theme.textTheme.bodySmall
                  ?.copyWith(fontWeight: FontWeight.w700),
            ),
            const SizedBox(width: 10),
            Expanded(
              child: Text(
                '${formatBytes(device.storageFreeBytes)} free of ${formatBytes(device.storageTotalBytes)}',
                overflow: TextOverflow.ellipsis,
                textAlign: TextAlign.right,
                style: theme.textTheme.bodySmall?.copyWith(
                  color: theme.colorScheme.onSurface.withOpacity(0.62),
                ),
              ),
            ),
          ],
        ),
        const SizedBox(height: 6),
        ClipRRect(
          borderRadius: BorderRadius.circular(99),
          child: LinearProgressIndicator(
            value: storageFraction,
            minHeight: 6,
            backgroundColor: spec.surfaceAlt,
            color: spec.primary,
          ),
        ),
      ],
    );

    return SectionCard(
      padding: const EdgeInsets.all(18),
      child: LayoutBuilder(
        builder: (context, constraints) {
          final watch = Container(
            width: 116,
            height: 150,
            decoration: BoxDecoration(
              borderRadius: BorderRadius.circular(32),
              gradient: const LinearGradient(
                begin: Alignment.topLeft,
                end: Alignment.bottomRight,
                colors: [Color(0xFF1B2B48), Color(0xFF070C16)],
              ),
              border: Border.all(color: const Color(0xFF3C5274), width: 2),
            ),
            child: Column(
              mainAxisAlignment: MainAxisAlignment.center,
              children: [
                const DualCoreMark(size: 42),
                const SizedBox(height: 10),
                Text(
                  device.activeOsName,
                  overflow: TextOverflow.ellipsis,
                  style: const TextStyle(
                      color: Color(0xFFF4F7FF),
                      fontSize: 11,
                      fontWeight: FontWeight.w700),
                ),
                const SizedBox(height: 3),
                Text(
                  '${device.batteryPercent}%',
                  style:
                      const TextStyle(color: Color(0xFF9AA8BF), fontSize: 10),
                ),
              ],
            ),
          );
          if (constraints.maxWidth > 540) {
            return Row(
              crossAxisAlignment: CrossAxisAlignment.center,
              children: [
                watch,
                const SizedBox(width: 22),
                Expanded(child: details),
              ],
            );
          }
          return Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              watch,
              const SizedBox(height: 16),
              details,
            ],
          );
        },
      ),
    );
  }
}

class _Metric extends StatelessWidget {
  const _Metric(
      {required this.icon,
      required this.label,
      required this.value,
      required this.color});
  final IconData icon;
  final String label;
  final String value;
  final Color color;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return Expanded(
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 9),
        decoration: BoxDecoration(
          color: color.withOpacity(0.09),
          borderRadius: BorderRadius.circular(14),
          border: Border.all(color: color.withOpacity(0.22)),
        ),
        child: Row(
          children: [
            Icon(icon, size: 18, color: color),
            const SizedBox(width: 7),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    label,
                    style: theme.textTheme.labelSmall?.copyWith(
                      color: theme.colorScheme.onSurface.withOpacity(0.55),
                    ),
                  ),
                  Text(
                    value,
                    overflow: TextOverflow.ellipsis,
                    style: theme.textTheme.bodySmall
                        ?.copyWith(fontWeight: FontWeight.w800),
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _QuickAction extends StatelessWidget {
  const _QuickAction({
    required this.icon,
    required this.title,
    required this.subtitle,
    required this.color,
    required this.onTap,
  });

  final IconData icon;
  final String title;
  final String subtitle;
  final Color color;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return SectionCard(
      margin: EdgeInsets.zero,
      padding: const EdgeInsets.all(12),
      onTap: onTap,
      child: Row(
        children: [
          Container(
            width: 38,
            height: 38,
            decoration: BoxDecoration(
              color: color.withOpacity(0.14),
              borderRadius: BorderRadius.circular(12),
            ),
            child: Icon(icon, color: color, size: 21),
          ),
          const SizedBox(width: 10),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              mainAxisAlignment: MainAxisAlignment.center,
              children: [
                Text(
                  title,
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: theme.textTheme.bodyMedium
                      ?.copyWith(fontWeight: FontWeight.w800),
                ),
                Text(
                  subtitle,
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: theme.textTheme.labelSmall?.copyWith(
                    color: theme.colorScheme.onSurface.withOpacity(0.55),
                  ),
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }
}
