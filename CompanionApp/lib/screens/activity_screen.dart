import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../models/activity_record.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';

class ActivityScreen extends StatelessWidget {
  const ActivityScreen({super.key, required this.state});
  final AppState state;

  @override
  Widget build(BuildContext context) {
    return StateView(
      state: state,
      builder: (context) {
        final theme = Theme.of(context);
        final spec = AppThemes.byId(state.themeId);
        final sessions = state.sessions;
        final logs = state.dailyLogs;
        final totalSeconds =
            sessions.fold<int>(0, (sum, s) => sum + s.durationSeconds);
        final measuredDistance = sessions
            .map((s) => s.distanceMeters)
            .whereType<double>()
            .fold<double>(0, (sum, d) => sum + d);

        return ListView(
          padding: const EdgeInsets.only(bottom: 28),
          children: [
            PageHeading(
              title: 'Activity',
              subtitle: 'SportOS daily logs, sessions and local records',
              trailing: StatusPill(label: 'Local data', color: spec.accent),
            ),
            if (logs.isNotEmpty) ...[
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 4, 20, 6),
                child: Text(
                  'SPORTOS DAILY STATS',
                  style: theme.textTheme.labelSmall?.copyWith(
                    fontWeight: FontWeight.w800,
                    letterSpacing: 1.2,
                    color: theme.colorScheme.onSurface.withOpacity(0.58),
                  ),
                ),
              ),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: Column(
                  children: logs
                      .map((log) => _DailyLogCard(state: state, log: log))
                      .toList(growable: false),
                ),
              ),
              const SizedBox(height: 10),
            ],
            if (sessions.isEmpty)
              const SizedBox(
                height: 430,
                child: EmptyState(
                  icon: Icons.directions_run_rounded,
                  title: 'No SportOS sessions yet',
                  message:
                      'Completed SportOS records will appear here after sync from the watch. The watch keeps working without a phone or account.',
                ),
              )
            else ...[
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: LayoutBuilder(
                  builder: (context, constraints) {
                    final width = constraints.maxWidth;
                    final cards = [
                      _SummaryCard(
                          label: 'Sessions', value: '${sessions.length}'),
                      _SummaryCard(
                          label: 'Total time',
                          value: formatDuration(totalSeconds)),
                      _SummaryCard(
                        label: 'Measured distance',
                        value: measuredDistance > 0
                            ? '${(measuredDistance / 1000).toStringAsFixed(2)} km'
                            : 'None',
                      ),
                    ];
                    if (width >= 600) {
                      return Row(
                        children: cards
                            .map((c) => Expanded(
                                child: Padding(
                                    padding: const EdgeInsets.only(right: 10),
                                    child: c)))
                            .toList(growable: false),
                      );
                    }
                    return Column(children: cards);
                  },
                ),
              ),
              const SizedBox(height: 4),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: Column(
                  children: sessions
                      .map((session) =>
                          _SessionCard(state: state, session: session))
                      .toList(growable: false),
                ),
              ),
            ],
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
              child: SectionCard(
                padding: const EdgeInsets.all(14),
                child: Row(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Icon(Icons.link_rounded, color: spec.muted, size: 20),
                    const SizedBox(width: 10),
                    Expanded(
                      child: Text(
                        'Strava upload runs only when enabled and linked on this phone. The watch marks a finished session and shows its state; it never holds a Strava password or token.',
                        style:
                            theme.textTheme.bodySmall?.copyWith(height: 1.35),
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
}

class _SummaryCard extends StatelessWidget {
  const _SummaryCard({required this.label, required this.value});
  final String label;
  final String value;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return SectionCard(
      padding: const EdgeInsets.all(14),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(
            label,
            style: theme.textTheme.labelSmall?.copyWith(
              color: theme.colorScheme.onSurface.withOpacity(0.58),
            ),
          ),
          const SizedBox(height: 4),
          Text(value,
              style: theme.textTheme.titleLarge
                  ?.copyWith(fontWeight: FontWeight.w900)),
        ],
      ),
    );
  }
}

class _DailyLogCard extends StatelessWidget {
  const _DailyLogCard({required this.state, required this.log});
  final AppState state;
  final DailyStatsLog log;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    final progress = log.stepGoal > 0
        ? (log.steps / log.stepGoal).clamp(0.0, 1.0).toDouble()
        : 0.0;
    return SectionCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Container(
                width: 42,
                height: 42,
                decoration: BoxDecoration(
                  color: spec.accent.withOpacity(0.14),
                  borderRadius: BorderRadius.circular(13),
                ),
                child: Icon(Icons.directions_walk_rounded, color: spec.accent),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      log.day,
                      style: theme.textTheme.titleSmall
                          ?.copyWith(fontWeight: FontWeight.w900),
                    ),
                    Text(
                      '${log.steps}${log.stepGoal > 0 ? ' / ${log.stepGoal}' : ''} steps',
                      style: theme.textTheme.bodySmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.66),
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                  ],
                ),
              ),
              StatusPill(
                label: log.source == 'sportos' ? 'SportOS' : log.source,
                color: spec.success,
              ),
            ],
          ),
          if (log.stepGoal > 0) ...[
            const SizedBox(height: 10),
            ClipRRect(
              borderRadius: BorderRadius.circular(99),
              child: LinearProgressIndicator(
                value: progress,
                minHeight: 5,
                backgroundColor: spec.surfaceAlt,
                color: spec.accent,
              ),
            ),
          ],
          const SizedBox(height: 8),
          Text(
            'Saved ${formatDateTime(log.updatedAt.toLocal())} · one log per day · repeats merge',
            style: theme.textTheme.labelSmall?.copyWith(
              color: theme.colorScheme.onSurface.withOpacity(0.55),
            ),
          ),
        ],
      ),
    );
  }
}

class _SessionCard extends StatelessWidget {
  const _SessionCard({required this.state, required this.session});
  final AppState state;
  final SportSession session;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    return SectionCard(
      onTap: () => _showSession(context),
      child: Row(
        children: [
          Container(
            width: 46,
            height: 46,
            decoration: BoxDecoration(
              color: spec.success.withOpacity(0.14),
              borderRadius: BorderRadius.circular(14),
            ),
            child: Icon(Icons.directions_run_rounded, color: spec.success),
          ),
          const SizedBox(width: 12),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  _sportLabel(session.sport),
                  style: theme.textTheme.titleSmall
                      ?.copyWith(fontWeight: FontWeight.w900),
                ),
                const SizedBox(height: 2),
                Text(
                  '${formatDate(session.startUtc)} · ${formatDuration(session.durationSeconds)}'
                  '${session.distanceMeters != null ? ' · ${(session.distanceMeters! / 1000).toStringAsFixed(2)} km' : ''}',
                  style: theme.textTheme.bodySmall?.copyWith(
                    color: theme.colorScheme.onSurface.withOpacity(0.62),
                  ),
                ),
                const SizedBox(height: 6),
                StatusPill(
                  label: session.uploadState.label,
                  color: _uploadColor(session.uploadState, spec),
                ),
              ],
            ),
          ),
          if (session.uploadState == StravaUploadState.failed)
            TextButton(
              onPressed: () => state.retryStravaUpload(session.id),
              child: const Text('Retry'),
            ),
          const Icon(Icons.chevron_right_rounded),
        ],
      ),
    );
  }

  Future<void> _showSession(BuildContext context) async {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    await showModalBottomSheet<void>(
      context: context,
      isScrollControlled: true,
      builder: (sheetContext) => SafeArea(
        child: Padding(
          padding: const EdgeInsets.fromLTRB(20, 16, 20, 24),
          child: SingleChildScrollView(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              mainAxisSize: MainAxisSize.min,
              children: [
                Row(
                  children: [
                    Expanded(
                      child: Text(
                        _sportLabel(session.sport),
                        style: theme.textTheme.headlineSmall
                            ?.copyWith(fontWeight: FontWeight.w900),
                      ),
                    ),
                    StatusPill(
                      label: session.uploadState.label,
                      color: _uploadColor(session.uploadState, spec),
                    ),
                  ],
                ),
                const SizedBox(height: 4),
                Text(
                  'Session ${session.id}',
                  style: theme.textTheme.bodySmall?.copyWith(
                    color: theme.colorScheme.onSurface.withOpacity(0.5),
                  ),
                ),
                const SizedBox(height: 16),
                _row(context, 'Start', formatDateTime(session.startUtc)),
                _row(context, 'Duration',
                    formatDuration(session.durationSeconds)),
                _row(
                  context,
                  'Distance',
                  session.distanceMeters == null
                      ? 'Not measured'
                      : '${(session.distanceMeters! / 1000).toStringAsFixed(2)} km (${session.distanceSource})',
                ),
                _row(context, 'Heart rate', 'Not available on stock V1'),
                _row(
                  context,
                  'Strava',
                  session.uploadState == StravaUploadState.uploaded &&
                          session.stravaActivityId != null
                      ? '${session.uploadState.label} · activity ${session.stravaActivityId}'
                      : session.uploadState.label,
                ),
                if (session.notes.isNotEmpty) ...[
                  const SizedBox(height: 8),
                  Text('Notes',
                      style: theme.textTheme.titleSmall
                          ?.copyWith(fontWeight: FontWeight.w800)),
                  const SizedBox(height: 4),
                  Text(session.notes),
                ],
                if (session.laps.isNotEmpty) ...[
                  const SizedBox(height: 14),
                  Text('Laps',
                      style: theme.textTheme.titleSmall
                          ?.copyWith(fontWeight: FontWeight.w800)),
                  const SizedBox(height: 6),
                  ...session.laps.map(
                    (lap) => _row(
                      context,
                      'Lap ${lap.index}',
                      formatDuration(lap.durationSeconds),
                    ),
                  ),
                ],
                const SizedBox(height: 12),
                if (session.uploadState == StravaUploadState.failed) ...[
                  FilledButton.tonal(
                    onPressed: () {
                      Navigator.of(context).pop();
                      state.retryStravaUpload(session.id);
                    },
                    child: const Text('Retry Strava upload'),
                  ),
                  const SizedBox(height: 8),
                ],
                Text(
                  'Strava upload runs only when enabled and linked on this phone.',
                  style: theme.textTheme.bodySmall?.copyWith(
                    color: theme.colorScheme.onSurface.withOpacity(0.62),
                  ),
                ),
              ],
            ),
          ),
        ),
      ),
    );
  }

  Widget _row(BuildContext context, String key, String value) {
    final theme = Theme.of(context);
    return Padding(
      padding: const EdgeInsets.only(bottom: 6),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(
            width: 98,
            child: Text(
              key,
              style: theme.textTheme.bodySmall?.copyWith(
                color: theme.colorScheme.onSurface.withOpacity(0.58),
              ),
            ),
          ),
          Expanded(
            child: Text(value,
                style: theme.textTheme.bodySmall
                    ?.copyWith(fontWeight: FontWeight.w700)),
          ),
        ],
      ),
    );
  }

  String _sportLabel(String sport) {
    if (sport.isEmpty) return 'Sport session';
    return sport.substring(0, 1).toUpperCase() + sport.substring(1);
  }

  Color _uploadColor(StravaUploadState state, AppThemeSpec spec) {
    switch (state) {
      case StravaUploadState.uploaded:
        return spec.success;
      case StravaUploadState.failed:
        return spec.error;
      case StravaUploadState.queued:
      case StravaUploadState.uploading:
        return spec.accent;
      case StravaUploadState.notLinked:
      case StravaUploadState.notQueued:
        return spec.muted;
    }
  }
}
