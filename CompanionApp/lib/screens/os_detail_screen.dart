import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../models/activity_record.dart';
import '../models/catalog_entry.dart';
import '../models/install_job.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';
import 'install_queue_screen.dart';

class OsDetailScreen extends StatelessWidget {
  const OsDetailScreen({super.key, required this.state, required this.entry});
  final AppState state;
  final CatalogueEntry entry;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: Text(entry.name,
            style: const TextStyle(fontWeight: FontWeight.w800)),
      ),
      body: StateView(
        state: state,
        builder: (context) {
          final theme = Theme.of(context);
          final spec = AppThemes.byId(state.themeId);
          final installed = state.installedFor(entry.id);
          final update = state.updateAvailable(entry);
          final job = state.latestJobFor(entry.id);
          final device = state.device;
          final color = categoryColor(entry.category, spec);
          final activeJob = job != null && job.state.isActive;
          final compatible =
              device != null && entry.isCompatible(device.profile);
          final busy = activeJob;
          final canRemove =
              installed != null && !protectedOsIds.contains(entry.id);

          return ListView(
            padding: const EdgeInsets.fromLTRB(20, 8, 20, 32),
            children: [
              Container(
                height: 190,
                padding: const EdgeInsets.all(20),
                decoration: BoxDecoration(
                  borderRadius: BorderRadius.circular(26),
                  gradient: LinearGradient(
                    begin: Alignment.topLeft,
                    end: Alignment.bottomRight,
                    colors: [
                      color.withOpacity(0.34),
                      spec.surface,
                      spec.background,
                    ],
                  ),
                  border: Border.all(color: color.withOpacity(0.35)),
                ),
                child: Stack(
                  children: [
                    Align(
                      alignment: Alignment.topRight,
                      child: Container(
                        width: 104,
                        height: 104,
                        alignment: Alignment.center,
                        decoration: BoxDecoration(
                          color: color.withOpacity(0.16),
                          borderRadius: BorderRadius.circular(28),
                          border: Border.all(
                              color: color.withOpacity(0.4), width: 2),
                        ),
                        child: Text(
                          entry.name.substring(0, 1).toUpperCase(),
                          style: TextStyle(
                              color: color,
                              fontSize: 50,
                              fontWeight: FontWeight.w900),
                        ),
                      ),
                    ),
                    Align(
                      alignment: Alignment.bottomLeft,
                      child: Column(
                        mainAxisSize: MainAxisSize.min,
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          StatusPill(label: entry.categoryLabel, color: color),
                          const SizedBox(height: 10),
                          Text(
                            entry.name,
                            style: theme.textTheme.headlineMedium
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                          const SizedBox(height: 2),
                          Text(
                            'Stable v${entry.version} · ${formatBytes(entry.sizeBytes)}',
                            style: theme.textTheme.bodyMedium?.copyWith(
                              color:
                                  theme.colorScheme.onSurface.withOpacity(0.7),
                              fontWeight: FontWeight.w600,
                            ),
                          ),
                        ],
                      ),
                    ),
                  ],
                ),
              ),
              const SizedBox(height: 16),
              _DetailCard(
                title: 'About',
                child: Text(
                  entry.description,
                  style: theme.textTheme.bodyMedium?.copyWith(height: 1.45),
                ),
              ),
              _DetailCard(
                title: 'Compatibility and package',
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    _kv(
                      context,
                      'Watch',
                      '${device?.model ?? 'DualCore V1'} · ${device?.profile ?? 'dc-v1'}',
                    ),
                    _kv(context, 'Minimum LauncherOS', entry.minLauncher),
                    _kv(
                      context,
                      'Signature',
                      'Verified Ed25519 metadata',
                    ),
                    _kv(context, 'SHA-256',
                        '${entry.sha256.substring(0, 16)}…'),
                    _kv(
                      context,
                      'Published',
                      entry.bundledInV2
                          ? 'Stable · present in V2 build set'
                          : 'Stable · Full Library',
                    ),
                    const SizedBox(height: 8),
                    Wrap(
                      spacing: 8,
                      runSpacing: 8,
                      children: [
                        StatusPill(
                          label: compatible
                              ? 'Compatible with V1'
                              : 'Not compatible',
                          color: compatible ? spec.success : spec.error,
                          icon: compatible
                              ? Icons.check_rounded
                              : Icons.close_rounded,
                        ),
                        StatusPill(
                            label: formatBytes(entry.sizeBytes),
                            color: spec.accent),
                        StatusPill(label: 'Stable', color: spec.success),
                      ],
                    ),
                  ],
                ),
              ),
              if (job != null) _JobCard(state: state, job: job),
              if (activeJob)
                Padding(
                  padding: const EdgeInsets.only(bottom: 12),
                  child: Text(
                    'Cancel is available before the watch commits the package.',
                    style: theme.textTheme.bodySmall?.copyWith(
                      color: theme.colorScheme.onSurface.withOpacity(0.6),
                    ),
                  ),
                ),
              if (entry.features.isNotEmpty)
                _DetailCard(
                  title: 'Features',
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: entry.features
                        .map((f) => _bullet(context, f))
                        .toList(growable: false),
                  ),
                ),
              _DetailCard(
                title: 'Release notes',
                child: Text(
                  entry.releaseNotes.isEmpty
                      ? 'No release notes supplied.'
                      : entry.releaseNotes,
                  style: theme.textTheme.bodyMedium?.copyWith(height: 1.45),
                ),
              ),
              if (entry.requirements.isNotEmpty)
                _DetailCard(
                  title: 'Requirements',
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: entry.requirements
                        .map((f) => _bullet(context, f))
                        .toList(growable: false),
                  ),
                ),
              if (entry.permissions.isNotEmpty)
                _DetailCard(
                  title: 'Permissions',
                  child: Wrap(
                    spacing: 8,
                    runSpacing: 8,
                    children: entry.permissions
                        .map((p) => StatusPill(label: p, color: spec.warning))
                        .toList(growable: false),
                  ),
                ),
              Wrap(
                spacing: 10,
                runSpacing: 10,
                children: [
                  if (installed == null || update)
                    FilledButton.icon(
                      onPressed: busy || device == null
                          ? null
                          : () => _confirmInstall(context, device),
                      icon: Icon(update
                          ? Icons.system_update_rounded
                          : Icons.download_rounded),
                      label: Text(update
                          ? 'Update to ${entry.version}'
                          : 'Install ${entry.name}'),
                    ),
                  if (installed != null)
                    OutlinedButton.icon(
                      onPressed: busy || device == null
                          ? null
                          : () => _launch(context),
                      icon: const Icon(Icons.play_arrow_rounded),
                      label: const Text('Launch'),
                    ),
                  if (installed != null && !canRemove)
                    const StatusPill(
                      label: 'Protected system',
                      color: Color(0xFF60A5FA),
                      icon: Icons.lock_rounded,
                    ),
                  if (canRemove)
                    OutlinedButton.icon(
                      onPressed: busy
                          ? null
                          : () => _confirmRemove(context, installed.name),
                      icon: const Icon(Icons.delete_outline_rounded),
                      label: const Text('Remove'),
                    ),
                ],
              ),
            ],
          );
        },
      ),
    );
  }

  Widget _kv(BuildContext context, String key, String value) {
    final theme = Theme.of(context);
    return Padding(
      padding: const EdgeInsets.only(bottom: 6),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(
            width: 140,
            child: Text(
              key,
              style: theme.textTheme.bodySmall?.copyWith(
                color: theme.colorScheme.onSurface.withOpacity(0.58),
                fontWeight: FontWeight.w600,
              ),
            ),
          ),
          Expanded(
            child: Text(
              value,
              style: theme.textTheme.bodySmall
                  ?.copyWith(fontWeight: FontWeight.w700),
            ),
          ),
        ],
      ),
    );
  }

  Widget _bullet(BuildContext context, String text) {
    final theme = Theme.of(context);
    return Padding(
      padding: const EdgeInsets.only(bottom: 7),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Padding(
            padding: const EdgeInsets.only(top: 6),
            child: Container(
              width: 5,
              height: 5,
              decoration: BoxDecoration(
                color: theme.colorScheme.primary,
                shape: BoxShape.circle,
              ),
            ),
          ),
          const SizedBox(width: 9),
          Expanded(
              child: Text(text,
                  style: theme.textTheme.bodyMedium?.copyWith(height: 1.35))),
        ],
      ),
    );
  }

  Future<void> _confirmInstall(BuildContext context, device) async {
    final theme = Theme.of(context);
    final willSwitch = device.activeOsId != 'launcheros';
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: Text('Install ${entry.name}?'),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Review the destination before you continue.',
                style: theme.textTheme.bodyMedium),
            const SizedBox(height: 14),
            _dialogLine(context, 'Device',
                '${device.name}${device.simulated ? ' (simulated)' : ''}'),
            _dialogLine(context, 'Version', entry.version),
            _dialogLine(context, 'Size', formatBytes(entry.sizeBytes)),
            _dialogLine(
                context, 'Destination', '/WATCH/bin/${entry.artifactName}'),
            const SizedBox(height: 12),
            Text(
              willSwitch
                  ? 'LauncherOS will open to finish the install. The app will reconnect after the watch switches.'
                  : 'LauncherOS will verify the package again and then commit it.',
              style: theme.textTheme.bodySmall?.copyWith(
                color: theme.colorScheme.onSurface.withOpacity(0.68),
                height: 1.35,
              ),
            ),
            const SizedBox(height: 8),
            Text(
              'The watch needs power and free storage. The app does not promise rollback.',
              style: theme.textTheme.bodySmall?.copyWith(
                color: theme.colorScheme.onSurface.withOpacity(0.68),
              ),
            ),
          ],
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.of(dialogContext).pop(false),
            child: const Text('Cancel'),
          ),
          FilledButton(
            onPressed: () => Navigator.of(dialogContext).pop(true),
            child: const Text('Start install'),
          ),
        ],
      ),
    );
    if (confirmed != true) return;
    await state.startInstall(entry);
    if (!context.mounted) return;
    openScreen(context, InstallQueueScreen(state: state));
  }

  Widget _dialogLine(BuildContext context, String key, String value) {
    final theme = Theme.of(context);
    return Padding(
      padding: const EdgeInsets.only(bottom: 6),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(
            width: 82,
            child: Text(
              key,
              style: theme.textTheme.bodySmall?.copyWith(
                color: theme.colorScheme.onSurface.withOpacity(0.58),
              ),
            ),
          ),
          Expanded(
            child: Text(
              value,
              style: theme.textTheme.bodySmall
                  ?.copyWith(fontWeight: FontWeight.w700),
            ),
          ),
        ],
      ),
    );
  }

  Future<void> _launch(BuildContext context) async {
    try {
      await state.launchOs(entry.id);
      if (!context.mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(
            content: Text('Launching ${entry.name} on the simulated watch.')),
      );
    } catch (e) {
      if (!context.mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text(_friendlyError(e))),
      );
    }
  }

  Future<void> _confirmRemove(BuildContext context, String name) async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: Text('Remove $name?'),
        content: const Text(
          'This removes the optional system from /WATCH/bin on the watch. LauncherOS and recovery files stay protected.',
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
      await state.removeOs(entry.id);
      if (!context.mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text('$name removed from the simulated watch.')),
      );
    } catch (e) {
      if (!context.mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text(_friendlyError(e))),
      );
    }
  }

  String _friendlyError(Object e) {
    final text = e.toString();
    if (text.contains('active one')) {
      return 'Launch another OS before removing the active one.';
    }
    if (text.contains('Protected')) {
      return 'This system is protected and cannot be removed.';
    }
    return 'The simulated watch could not complete that action.';
  }
}

class _DetailCard extends StatelessWidget {
  const _DetailCard({required this.title, required this.child});
  final String title;
  final Widget child;

  @override
  Widget build(BuildContext context) {
    return SectionCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(
            title,
            style: Theme.of(context)
                .textTheme
                .titleSmall
                ?.copyWith(fontWeight: FontWeight.w800),
          ),
          const SizedBox(height: 8),
          child,
        ],
      ),
    );
  }
}

class _JobCard extends StatelessWidget {
  const _JobCard({required this.state, required this.job});
  final AppState state;
  final dynamic job;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    final pct = (job.progress.toDouble() * 100).round();
    final failed = job.state.toString().contains('failed');
    return SectionCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Expanded(
                child: Text(
                  'Install progress',
                  style: theme.textTheme.titleSmall
                      ?.copyWith(fontWeight: FontWeight.w800),
                ),
              ),
              StatusPill(
                label: failed ? 'Failed' : job.state.label,
                color: failed ? spec.error : spec.accent,
              ),
            ],
          ),
          const SizedBox(height: 10),
          ClipRRect(
            borderRadius: BorderRadius.circular(99),
            child: LinearProgressIndicator(
              value: job.progress.toDouble().clamp(0.0, 1.0),
              minHeight: 8,
              backgroundColor: spec.surfaceAlt,
              color: failed ? spec.error : spec.primary,
            ),
          ),
          const SizedBox(height: 8),
          Text(
            job.bytesTotal > 0
                ? '${formatBytes(job.bytesDone)} / ${formatBytes(job.bytesTotal)} · $pct%'
                : '$pct%',
            style: theme.textTheme.bodySmall?.copyWith(
              color: theme.colorScheme.onSurface.withOpacity(0.62),
            ),
          ),
          if (job.error != null) ...[
            const SizedBox(height: 8),
            Text(
              job.error.toString(),
              style: theme.textTheme.bodySmall?.copyWith(color: spec.error),
            ),
          ],
          if (failed) ...[
            const SizedBox(height: 10),
            OutlinedButton.icon(
              onPressed: () => state.retryJob(job),
              icon: const Icon(Icons.refresh_rounded),
              label: const Text('Retry'),
            ),
          ],
        ],
      ),
    );
  }
}
