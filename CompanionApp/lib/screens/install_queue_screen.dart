import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../models/install_job.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';

class InstallQueueScreen extends StatelessWidget {
  const InstallQueueScreen({super.key, required this.state});
  final AppState state;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('Install queue',
            style: TextStyle(fontWeight: FontWeight.w800)),
      ),
      body: StateView(
        state: state,
        builder: (context) {
          final theme = Theme.of(context);
          final spec = AppThemes.byId(state.themeId);
          if (state.jobs.isEmpty) {
            return const EmptyState(
              icon: Icons.download_done_rounded,
              title: 'No install jobs yet',
              message:
                  'Choose a stable OS in the Library to start an install. Progress follows real download bytes and watch states.',
            );
          }
          return ListView(
            padding: const EdgeInsets.fromLTRB(20, 8, 20, 32),
            children: [
              SectionCard(
                padding: const EdgeInsets.all(12),
                child: Row(
                  children: [
                    Icon(Icons.shield_rounded, color: spec.success, size: 20),
                    const SizedBox(width: 10),
                    Expanded(
                      child: Text(
                        'The app checks the package metadata and SHA-256. The watch checks both again before commit. Cancel works only before the commit phase.',
                        style:
                            theme.textTheme.bodySmall?.copyWith(height: 1.35),
                      ),
                    ),
                  ],
                ),
              ),
              const SizedBox(height: 4),
              ...state.jobs.map((job) => _JobTile(state: state, job: job)),
            ],
          );
        },
      ),
    );
  }
}

class _JobTile extends StatelessWidget {
  const _JobTile({required this.state, required this.job});
  final AppState state;
  final InstallJob job;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    final failed = job.state == InstallState.failed;
    final installed = job.state == InstallState.installed;
    final cancelled = job.state == InstallState.cancelled ||
        job.state == InstallState.interrupted;
    final color = installed
        ? spec.success
        : failed
            ? spec.error
            : cancelled
                ? spec.muted
                : spec.accent;
    final entry = state.entryFor(job.osId);
    final pct = (job.progress * 100).round();

    return SectionCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Container(
                width: 42,
                height: 42,
                alignment: Alignment.center,
                decoration: BoxDecoration(
                  color: color.withOpacity(0.14),
                  borderRadius: BorderRadius.circular(13),
                  border: Border.all(color: color.withOpacity(0.35)),
                ),
                child: Icon(
                  installed
                      ? Icons.check_rounded
                      : failed
                          ? Icons.error_outline_rounded
                          : Icons.system_update_rounded,
                  color: color,
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      job.name,
                      style: theme.textTheme.titleMedium
                          ?.copyWith(fontWeight: FontWeight.w900),
                    ),
                    Text(
                      'Version ${job.version}',
                      style: theme.textTheme.bodySmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.6),
                      ),
                    ),
                  ],
                ),
              ),
              StatusPill(label: job.state.label, color: color),
            ],
          ),
          const SizedBox(height: 12),
          ClipRRect(
            borderRadius: BorderRadius.circular(99),
            child: LinearProgressIndicator(
              value: job.progress.clamp(0.0, 1.0),
              minHeight: 8,
              backgroundColor: spec.surfaceAlt,
              color: color,
            ),
          ),
          const SizedBox(height: 8),
          Row(
            children: [
              Expanded(
                child: Text(
                  job.state == InstallState.downloading
                      ? '${formatBytes(job.bytesDone)} of ${formatBytes(job.bytesTotal)} · $pct%'
                      : '${job.state.label} · $pct%',
                  style: theme.textTheme.bodySmall?.copyWith(
                    color: theme.colorScheme.onSurface.withOpacity(0.65),
                  ),
                ),
              ),
              Text(
                formatDateTime(job.createdAt),
                style: theme.textTheme.labelSmall?.copyWith(
                  color: theme.colorScheme.onSurface.withOpacity(0.45),
                ),
              ),
            ],
          ),
          if (job.error != null) ...[
            const SizedBox(height: 8),
            Text(
              job.error!,
              style: theme.textTheme.bodySmall
                  ?.copyWith(color: failed ? spec.error : spec.muted),
            ),
          ],
          if (job.state.canCancel) ...[
            const SizedBox(height: 10),
            OutlinedButton.icon(
              onPressed: () => state.cancelJob(job.id),
              icon: const Icon(Icons.close_rounded),
              label: const Text('Cancel before commit'),
            ),
          ],
          if (failed && entry != null) ...[
            const SizedBox(height: 10),
            OutlinedButton.icon(
              onPressed: () => state.retryJob(job),
              icon: const Icon(Icons.refresh_rounded),
              label: const Text('Retry install'),
            ),
          ],
          if (installed) ...[
            const SizedBox(height: 10),
            OutlinedButton.icon(
              onPressed: () async {
                try {
                  await state.launchOs(job.osId);
                  if (!context.mounted) return;
                  ScaffoldMessenger.of(context).showSnackBar(
                    SnackBar(
                        content: Text(
                            'Launching ${job.name} on the simulated watch.')),
                  );
                } catch (_) {
                  if (!context.mounted) return;
                  ScaffoldMessenger.of(context).showSnackBar(
                    const SnackBar(
                        content: Text(
                            'Could not launch the OS. Check the watch connection.')),
                  );
                }
              },
              icon: const Icon(Icons.play_arrow_rounded),
              label: const Text('Launch'),
            ),
          ],
        ],
      ),
    );
  }
}
