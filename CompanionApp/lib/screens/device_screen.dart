import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../models/activity_record.dart';
import '../models/device_models.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';

class DeviceScreen extends StatelessWidget {
  const DeviceScreen({super.key, required this.state});
  final AppState state;

  @override
  Widget build(BuildContext context) {
    return StateView(
      state: state,
      builder: (context) {
        final theme = Theme.of(context);
        final spec = AppThemes.byId(state.themeId);
        final device = state.device;
        if (device == null) {
          return const Center(child: CircularProgressIndicator());
        }
        final usedFraction = device.storageTotalBytes == 0
            ? 0.0
            : (device.storageUsedBytes / device.storageTotalBytes)
                .clamp(0.0, 1.0);

        return ListView(
          padding: const EdgeInsets.only(bottom: 28),
          children: [
            PageHeading(
              title: 'My device',
              subtitle:
                  'DualCore V1 · LauncherOS mapping v${device.launcherMappingVersion}',
              trailing: StatusPill(
                label: device.simulated ? 'Simulated' : 'Connected',
                color: device.simulated ? spec.warning : spec.success,
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 0),
              child: SectionCard(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Row(
                      children: [
                        Container(
                          width: 58,
                          height: 70,
                          decoration: BoxDecoration(
                            borderRadius: BorderRadius.circular(18),
                            gradient: const LinearGradient(
                              begin: Alignment.topLeft,
                              end: Alignment.bottomRight,
                              colors: [Color(0xFF1B2B48), Color(0xFF070C16)],
                            ),
                            border: Border.all(color: const Color(0xFF3C5274)),
                          ),
                          child: const Center(child: DualCoreMark(size: 32)),
                        ),
                        const SizedBox(width: 14),
                        Expanded(
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Text(
                                device.name,
                                style: theme.textTheme.titleMedium
                                    ?.copyWith(fontWeight: FontWeight.w900),
                              ),
                              const SizedBox(height: 2),
                              Text(
                                'Active: ${device.activeOsName} · ${device.batteryPercent}% battery',
                                style: theme.textTheme.bodySmall?.copyWith(
                                  color: theme.colorScheme.onSurface
                                      .withOpacity(0.65),
                                ),
                              ),
                              const SizedBox(height: 2),
                              Text(
                                'LauncherOS ${device.launcherVersion} · Firmware ${device.firmwareVersion}',
                                style: theme.textTheme.labelSmall?.copyWith(
                                  color: theme.colorScheme.onSurface
                                      .withOpacity(0.5),
                                ),
                              ),
                            ],
                          ),
                        ),
                        IconButton.filledTonal(
                          tooltip: 'Repair or reconnect',
                          onPressed: () => _reconnect(context),
                          icon: const Icon(Icons.link_rounded),
                        ),
                      ],
                    ),
                    const SizedBox(height: 16),
                    Row(
                      children: [
                        Expanded(
                          child: Text(
                            'Watch storage',
                            style: theme.textTheme.labelMedium
                                ?.copyWith(fontWeight: FontWeight.w800),
                          ),
                        ),
                        Text(
                          '${formatBytes(device.storageFreeBytes)} free',
                          style: theme.textTheme.bodySmall?.copyWith(
                            color:
                                theme.colorScheme.onSurface.withOpacity(0.65),
                          ),
                        ),
                      ],
                    ),
                    const SizedBox(height: 6),
                    ClipRRect(
                      borderRadius: BorderRadius.circular(99),
                      child: LinearProgressIndicator(
                        value: usedFraction,
                        minHeight: 8,
                        backgroundColor: spec.surfaceAlt,
                        color: spec.primary,
                      ),
                    ),
                    const SizedBox(height: 10),
                    Wrap(
                      spacing: 8,
                      runSpacing: 8,
                      children: [
                        StatusPill(
                            label:
                                'LauncherOS mapping v${device.launcherMappingVersion}',
                            color: spec.accent),
                        StatusPill(
                            label: 'Profile ${device.profile}',
                            color: spec.muted),
                        StatusPill(
                          label: device.simulated
                              ? 'Mock transport'
                              : 'Real transport',
                          color: device.simulated ? spec.warning : spec.success,
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
              child: Text(
                'Installed systems',
                style: theme.textTheme.titleMedium
                    ?.copyWith(fontWeight: FontWeight.w800),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 8, 20, 0),
              child: Column(
                children: state.inventory
                    .map(
                      (item) => _InstalledTile(
                        state: state,
                        item: item,
                        active: item.osId == device.activeOsId,
                      ),
                    )
                    .toList(growable: false),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
              child: Text(
                'Wi-Fi networks',
                style: theme.textTheme.titleMedium
                    ?.copyWith(fontWeight: FontWeight.w800),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 8, 20, 0),
              child: SectionCard(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    ...device.wifiNetworks.map(
                      (network) => Padding(
                        padding: const EdgeInsets.only(bottom: 10),
                        child: Row(
                          children: [
                            Icon(
                              network.connected
                                  ? Icons.wifi_rounded
                                  : Icons.wifi_password_rounded,
                              color: network.connected
                                  ? spec.success
                                  : theme.colorScheme.onSurface
                                      .withOpacity(0.55),
                              size: 20,
                            ),
                            const SizedBox(width: 10),
                            Expanded(
                              child: Column(
                                crossAxisAlignment: CrossAxisAlignment.start,
                                children: [
                                  Text(
                                    network.ssid,
                                    style: theme.textTheme.bodyMedium
                                        ?.copyWith(fontWeight: FontWeight.w800),
                                  ),
                                  Text(
                                    'Priority ${network.priority} · 2.4 GHz',
                                    style: theme.textTheme.labelSmall?.copyWith(
                                      color: theme.colorScheme.onSurface
                                          .withOpacity(0.55),
                                    ),
                                  ),
                                ],
                              ),
                            ),
                            if (network.connected)
                              StatusPill(
                                  label: 'Connected', color: spec.success),
                          ],
                        ),
                      ),
                    ),
                    Text(
                      'The watch config file at /WATCH/wifi/config.txt stays authoritative. Network editing needs the real watch link; this build shows simulated data.',
                      style: theme.textTheme.bodySmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.58),
                        height: 1.35,
                      ),
                    ),
                  ],
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
              child: SectionCard(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Row(
                      children: [
                        Icon(Icons.phone_android_rounded,
                            color: spec.accent, size: 20),
                        const SizedBox(width: 8),
                        Expanded(
                          child: Text(
                            'Install requests mapped to LauncherOS',
                            style: theme.textTheme.titleSmall
                                ?.copyWith(fontWeight: FontWeight.w800),
                          ),
                        ),
                      ],
                    ),
                    const SizedBox(height: 8),
                    if (state.pending.isEmpty)
                      Text(
                        'No pending requests. A downloaded package appears in /WATCH/bin and in the LauncherOS app list after it is verified.',
                        style:
                            theme.textTheme.bodySmall?.copyWith(height: 1.35),
                      )
                    else
                      ...state.pending.map(
                        (p) => Padding(
                          padding: const EdgeInsets.only(bottom: 8),
                          child: Row(
                            children: [
                              Expanded(child: Text('${p.name} ${p.version}')),
                              StatusPill(
                                label: p.state.name,
                                color: p.state == PendingInstallState.failed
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
          ],
        );
      },
    );
  }

  Future<void> _reconnect(BuildContext context) async {
    try {
      await state.reconnect();
      if (!context.mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text('Reconnected to the simulated watch.')),
      );
    } catch (_) {
      if (!context.mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text('Reconnect failed.')),
      );
    }
  }
}

class _InstalledTile extends StatelessWidget {
  const _InstalledTile(
      {required this.state, required this.item, required this.active});
  final AppState state;
  final InstalledOs item;
  final bool active;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    final protected = protectedOsIds.contains(item.osId);
    return SectionCard(
      padding: const EdgeInsets.all(14),
      child: Row(
        children: [
          Container(
            width: 40,
            height: 40,
            alignment: Alignment.center,
            decoration: BoxDecoration(
              color: spec.primary.withOpacity(0.12),
              borderRadius: BorderRadius.circular(12),
            ),
            child: Text(
              item.name.substring(0, 1).toUpperCase(),
              style: TextStyle(color: spec.accent, fontWeight: FontWeight.w900),
            ),
          ),
          const SizedBox(width: 12),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(
                  children: [
                    Flexible(
                      child: Text(
                        item.name,
                        overflow: TextOverflow.ellipsis,
                        style: theme.textTheme.titleSmall
                            ?.copyWith(fontWeight: FontWeight.w900),
                      ),
                    ),
                    if (active) ...[
                      const SizedBox(width: 8),
                      StatusPill(label: 'Active', color: spec.success),
                    ],
                  ],
                ),
                const SizedBox(height: 2),
                Text(
                  'v${item.version}${protected ? ' · protected' : ' · optional'}',
                  style: theme.textTheme.bodySmall?.copyWith(
                    color: theme.colorScheme.onSurface.withOpacity(0.6),
                  ),
                ),
              ],
            ),
          ),
          PopupMenuButton<String>(
            tooltip: 'Actions for ${item.name}',
            onSelected: (action) => _onAction(context, action),
            itemBuilder: (menuContext) => [
              if (!active)
                const PopupMenuItem(
                  value: 'launch',
                  child: ListTile(
                    contentPadding: EdgeInsets.zero,
                    leading: Icon(Icons.play_arrow_rounded),
                    title: Text('Launch'),
                  ),
                ),
              if (!protected && !active)
                const PopupMenuItem(
                  value: 'remove',
                  child: ListTile(
                    contentPadding: EdgeInsets.zero,
                    leading: Icon(Icons.delete_outline_rounded),
                    title: Text('Remove'),
                  ),
                ),
              if (protected || active)
                const PopupMenuItem(
                  value: 'none',
                  enabled: false,
                  child: Text('No remove action'),
                ),
            ],
          ),
        ],
      ),
    );
  }

  Future<void> _onAction(BuildContext context, String action) async {
    if (action == 'launch') {
      try {
        await state.launchOs(item.osId);
        if (!context.mounted) return;
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(
              content: Text('Launching ${item.name} on the simulated watch.')),
        );
      } catch (_) {
        if (!context.mounted) return;
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('Could not launch that OS.')),
        );
      }
      return;
    }
    if (action == 'remove') {
      final confirmed = await showDialog<bool>(
        context: context,
        builder: (dialogContext) => AlertDialog(
          title: Text('Remove ${item.name}?'),
          content: const Text(
            'This removes the optional firmware from the watch. LauncherOS and recovery files stay protected.',
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.of(dialogContext).pop(false),
              child: const Text('Cancel'),
            ),
            FilledButton(
              onPressed: () => Navigator.of(dialogContext).pop(true),
              child: const Text('Remove'),
            ),
          ],
        ),
      );
      if (confirmed != true) return;
      try {
        await state.removeOs(item.osId);
        if (!context.mounted) return;
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('${item.name} removed.')),
        );
      } catch (_) {
        if (!context.mounted) return;
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('Could not remove that OS.')),
        );
      }
    }
  }
}
