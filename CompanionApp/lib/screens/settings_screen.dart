import 'package:flutter/material.dart';

import '../config/app_config.dart';
import '../data/app_state.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';

class SettingsScreen extends StatelessWidget {
  const SettingsScreen({super.key, required this.state});
  final AppState state;

  @override
  Widget build(BuildContext context) {
    return StateView(
      state: state,
      builder: (context) {
        final theme = Theme.of(context);
        final spec = AppThemes.byId(state.themeId);
        return ListView(
          padding: const EdgeInsets.only(bottom: 32),
          children: [
            const PageHeading(
              title: 'Settings',
              subtitle: 'Local profile, appearance, sync and diagnostics',
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 0),
              child: SectionCard(
                child: Row(
                  children: [
                    AppAvatar(name: state.profileName, size: 56),
                    const SizedBox(width: 14),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            state.profileName,
                            style: theme.textTheme.titleMedium
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                          const SizedBox(height: 2),
                          Text(
                            'Local profile · initials avatar',
                            style: theme.textTheme.bodySmall?.copyWith(
                              color:
                                  theme.colorScheme.onSurface.withOpacity(0.6),
                            ),
                          ),
                        ],
                      ),
                    ),
                    OutlinedButton(
                      onPressed: () => _editName(context),
                      child: const Text('Edit'),
                    ),
                  ],
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 0),
              child: SectionCard(
                onTap: () => _showThemePicker(context),
                child: Row(
                  children: [
                    Container(
                      width: 42,
                      height: 42,
                      decoration: BoxDecoration(
                        borderRadius: BorderRadius.circular(13),
                        gradient:
                            LinearGradient(colors: [spec.primary, spec.accent]),
                      ),
                      child: Icon(Icons.palette_rounded, color: spec.onPrimary),
                    ),
                    const SizedBox(width: 12),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            'Appearance',
                            style: theme.textTheme.titleSmall
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                          Text(
                            '${spec.label} · ${spec.description}',
                            maxLines: 2,
                            overflow: TextOverflow.ellipsis,
                            style: theme.textTheme.bodySmall?.copyWith(
                              color:
                                  theme.colorScheme.onSurface.withOpacity(0.62),
                            ),
                          ),
                        ],
                      ),
                    ),
                    const Icon(Icons.chevron_right_rounded),
                  ],
                ),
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
                        Icon(Icons.link_rounded, color: spec.muted, size: 20),
                        const SizedBox(width: 8),
                        Expanded(
                          child: Text(
                            'Strava connection',
                            style: theme.textTheme.titleSmall
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                        ),
                        StatusPill(
                          label: state.stravaLinked ? 'Linked' : 'Not linked',
                          color: state.stravaLinked ? spec.success : spec.muted,
                        ),
                      ],
                    ),
                    const SizedBox(height: 8),
                    Text(
                      'Each user links their own Strava account in the system browser with PKCE. Tokens stay in this phone secure storage. No key or token goes in the watch or the app.',
                      style: theme.textTheme.bodySmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.66),
                        height: 1.35,
                      ),
                    ),
                    const SizedBox(height: 8),
                    Text(
                      'Queued ${state.stravaQueued.length} · Uploaded ${state.stravaUploaded.length} · Failed ${state.stravaFailed.length}',
                      style: theme.textTheme.labelSmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.62),
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                    if (state.stravaWarning != null) ...[
                      const SizedBox(height: 6),
                      Text(
                        state.stravaWarning!,
                        style: theme.textTheme.bodySmall?.copyWith(
                          color: spec.error,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                    ],
                    const SizedBox(height: 10),
                    Wrap(
                      spacing: 8,
                      runSpacing: 8,
                      children: [
                        if (!state.stravaLinked)
                          FilledButton.tonal(
                            onPressed: state.stravaConnecting
                                ? null
                                : state.connectStrava,
                            child: Text(state.stravaConnecting
                                ? 'Opening Strava…'
                                : 'Connect Strava'),
                          ),
                        if (state.stravaLinked)
                          OutlinedButton(
                            onPressed: state.unlinkStrava,
                            child: const Text('Unlink Strava'),
                          ),
                        if (state.stravaFailed.isNotEmpty)
                          OutlinedButton.icon(
                            onPressed: state.retryAllFailedStrava,
                            icon: const Icon(Icons.refresh_rounded),
                            label: const Text('Retry failed'),
                          ),
                      ],
                    ),
                    const Divider(height: 24),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Upload finished SportOS sessions to Strava'),
                      subtitle: const Text('Off by default. The watch only marks and shows state.'),
                      value: state.stravaUploadEnabled,
                      onChanged: state.setStravaUploadEnabled,
                    ),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Wi-Fi only for Strava uploads'),
                      subtitle: const Text('On by default. Mobile data is not used.'),
                      value: state.stravaWifiOnly,
                      onChanged: state.setStravaWifiOnly,
                    ),
                  ],
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 0),
              child: SectionCard(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      'Catalogue and sync',
                      style: theme.textTheme.titleSmall
                          ?.copyWith(fontWeight: FontWeight.w900),
                    ),
                    const SizedBox(height: 10),
                    Text(
                      'Catalogue endpoint',
                      style: theme.textTheme.labelSmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.58),
                      ),
                    ),
                    const SizedBox(height: 3),
                    SelectableText(
                      state.baseUrl,
                      style: theme.textTheme.bodySmall?.copyWith(
                        fontFamily: 'monospace',
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                    const SizedBox(height: 4),
                    Text(
                      '${state.offline ? 'Offline · cached' : 'Online'} · Last refresh ${formatDateTime(state.catalogueFetchedAt)}',
                      style: theme.textTheme.labelSmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.55),
                      ),
                    ),
                    const SizedBox(height: 8),
                    OutlinedButton.icon(
                      onPressed: state.refreshing ? null : state.refreshLibrary,
                      icon: const Icon(Icons.refresh_rounded),
                      label: const Text('Refresh catalogue'),
                    ),
                    const Divider(height: 26),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Check for updates automatically'),
                      subtitle: const Text('Only stable, compatible releases'),
                      value: state.autoCheckUpdates,
                      onChanged: state.setAutoCheckUpdates,
                    ),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Use Wi-Fi for transfers'),
                      subtitle:
                          const Text('Keep large transfers off mobile data'),
                      value: state.wifiOnlyTransfers,
                      onChanged: state.setWifiOnly,
                    ),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Notifications'),
                      subtitle:
                          const Text('Install and sync status on this device'),
                      value: state.notificationsEnabled,
                      onChanged: state.setNotifications,
                    ),
                  ],
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 0),
              child: SectionCard(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      'Privacy and data',
                      style: theme.textTheme.titleSmall
                          ?.copyWith(fontWeight: FontWeight.w900),
                    ),
                    const SizedBox(height: 8),
                    Text(
                      'Activity and location stay local by default. Pairing, downloads and local history need no account. Strava upload runs only when you turn it on and link your own account. No analytics service is used.',
                      style: theme.textTheme.bodySmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.66),
                        height: 1.35,
                      ),
                    ),
                    const SizedBox(height: 10),
                    OutlinedButton.icon(
                      onPressed: () => _showExport(context),
                      icon: const Icon(Icons.file_download_outlined),
                      label: const Text('Export local data (JSON)'),
                    ),
                  ],
                ),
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
                        Expanded(
                          child: Text(
                            'Diagnostics',
                            style: theme.textTheme.titleSmall
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                        ),
                        StatusPill(
                          label: state.device?.simulated == true
                              ? 'Simulated transport'
                              : 'Watch link',
                          color: state.device?.simulated == true
                              ? spec.warning
                              : spec.success,
                        ),
                      ],
                    ),
                    const SizedBox(height: 8),
                    Text(
                      'Endpoint: ${AppConfig.catalogBaseUrl}',
                      style: theme.textTheme.labelSmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.58),
                      ),
                    ),
                    const SizedBox(height: 8),
                    Container(
                      width: double.infinity,
                      padding: const EdgeInsets.all(10),
                      decoration: BoxDecoration(
                        color: spec.surfaceAlt.withOpacity(0.55),
                        borderRadius: BorderRadius.circular(12),
                      ),
                      child: SelectableText(
                        state.diagnostics.isEmpty
                            ? 'No diagnostics yet.'
                            : state.diagnostics.take(7).join('\n'),
                        style: theme.textTheme.labelSmall?.copyWith(
                          fontFamily: 'monospace',
                          height: 1.4,
                        ),
                      ),
                    ),
                  ],
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 0),
              child: SectionCard(
                child: Row(
                  children: [
                    const DualCoreMark(size: 38),
                    const SizedBox(width: 12),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            'DualCore Connect ${AppConfig.appVersion}',
                            style: theme.textTheme.bodyMedium
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                          Text(
                            'Profile ${AppConfig.deviceProfile} · ${AppConfig.deviceModel}',
                            style: theme.textTheme.labelSmall?.copyWith(
                              color:
                                  theme.colorScheme.onSurface.withOpacity(0.55),
                            ),
                          ),
                        ],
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

  Future<void> _editName(BuildContext context) async {
    final controller = TextEditingController(text: state.profileName);
    final name = await showDialog<String>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: const Text('Display name'),
        content: TextField(
          controller: controller,
          autofocus: true,
          maxLength: 32,
          decoration: const InputDecoration(
            labelText: 'Local profile name',
            counterText: '',
          ),
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.of(dialogContext).pop(),
            child: const Text('Cancel'),
          ),
          FilledButton(
            onPressed: () => Navigator.of(dialogContext).pop(controller.text),
            child: const Text('Save'),
          ),
        ],
      ),
    );
    controller.dispose();
    if (name != null) await state.setProfileName(name);
  }

  Future<void> _showThemePicker(BuildContext context) async {
    await showModalBottomSheet<void>(
      context: context,
      isScrollControlled: true,
      builder: (sheetContext) => SizedBox(
        height: MediaQuery.of(sheetContext).size.height * 0.82,
        child: _ThemePicker(state: state),
      ),
    );
  }

  Future<void> _showExport(BuildContext context) async {
    final data = await state.exportData();
    if (!context.mounted) return;
    await showDialog<void>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: const Text('Local data export'),
        content: SizedBox(
          width: 520,
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxHeight: 380),
            child: SingleChildScrollView(
              child: SelectableText(
                data,
                style: const TextStyle(
                    fontFamily: 'monospace', fontSize: 11, height: 1.4),
              ),
            ),
          ),
        ),
        actions: [
          FilledButton(
            onPressed: () => Navigator.of(dialogContext).pop(),
            child: const Text('Close'),
          ),
        ],
      ),
    );
  }
}

class _ThemePicker extends StatefulWidget {
  const _ThemePicker({required this.state});
  final AppState state;

  @override
  State<_ThemePicker> createState() => _ThemePickerState();
}

class _ThemePickerState extends State<_ThemePicker> {
  late String _selected;

  @override
  void initState() {
    super.initState();
    _selected = widget.state.themeId;
  }

  @override
  Widget build(BuildContext context) {
    final current = AppThemes.byId(_selected);
    return SafeArea(
      child: Column(
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 14, 12, 6),
            child: Row(
              children: [
                Expanded(
                  child: Text(
                    'Appearance',
                    style: Theme.of(context)
                        .textTheme
                        .titleLarge
                        ?.copyWith(fontWeight: FontWeight.w900),
                  ),
                ),
                IconButton(
                  onPressed: () => Navigator.of(context).pop(),
                  icon: const Icon(Icons.close_rounded),
                ),
              ],
            ),
          ),
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 20),
            child: Container(
              height: 84,
              padding: const EdgeInsets.all(12),
              decoration: BoxDecoration(
                color: current.background,
                borderRadius: BorderRadius.circular(18),
                border: Border.all(color: current.border),
              ),
              child: Row(
                children: [
                  Container(
                    width: 48,
                    height: 48,
                    decoration: BoxDecoration(
                      color: current.primary,
                      borderRadius: BorderRadius.circular(14),
                    ),
                    child: Icon(Icons.watch_rounded, color: current.onPrimary),
                  ),
                  const SizedBox(width: 12),
                  Expanded(
                    child: Column(
                      mainAxisAlignment: MainAxisAlignment.center,
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                          current.label,
                          style: TextStyle(
                              color: current.text,
                              fontWeight: FontWeight.w900,
                              fontSize: 16),
                        ),
                        const SizedBox(height: 2),
                        Text(
                          current.description,
                          maxLines: 2,
                          overflow: TextOverflow.ellipsis,
                          style: TextStyle(color: current.muted, fontSize: 12),
                        ),
                      ],
                    ),
                  ),
                  Container(
                    padding:
                        const EdgeInsets.symmetric(horizontal: 12, vertical: 8),
                    decoration: BoxDecoration(
                      color: current.primary,
                      borderRadius: BorderRadius.circular(12),
                      border: Border.all(color: current.border),
                    ),
                    child: Text(
                      'Primary',
                      style: TextStyle(
                        color: current.onPrimary,
                        fontWeight: FontWeight.w700,
                        fontSize: 12,
                      ),
                    ),
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          Expanded(
            child: ListView.builder(
              padding: const EdgeInsets.symmetric(horizontal: 20, vertical: 6),
              itemCount: AppThemes.all.length,
              itemBuilder: (context, index) {
                final spec = AppThemes.all[index];
                final selected = spec.id == _selected;
                return Padding(
                  padding: const EdgeInsets.only(bottom: 8),
                  child: Material(
                    color: Theme.of(context).colorScheme.surface,
                    shape: RoundedRectangleBorder(
                      borderRadius: BorderRadius.circular(16),
                      side: BorderSide(
                        color: selected
                            ? Theme.of(context).colorScheme.primary
                            : Theme.of(context).dividerColor,
                        width: selected ? 1.5 : 1,
                      ),
                    ),
                    child: InkWell(
                      borderRadius: BorderRadius.circular(16),
                      onTap: () => setState(() => _selected = spec.id),
                      child: Padding(
                        padding: const EdgeInsets.all(12),
                        child: Row(
                          children: [
                            Container(
                              width: 44,
                              height: 44,
                              decoration: BoxDecoration(
                                borderRadius: BorderRadius.circular(12),
                                border: Border.all(color: spec.border),
                                gradient: LinearGradient(
                                    colors: [spec.background, spec.primary]),
                              ),
                            ),
                            const SizedBox(width: 12),
                            Expanded(
                              child: Column(
                                crossAxisAlignment: CrossAxisAlignment.start,
                                children: [
                                  Text(
                                    spec.label,
                                    style: Theme.of(context)
                                        .textTheme
                                        .bodyMedium
                                        ?.copyWith(fontWeight: FontWeight.w900),
                                  ),
                                  Text(
                                    spec.description,
                                    maxLines: 1,
                                    overflow: TextOverflow.ellipsis,
                                    style: Theme.of(context)
                                        .textTheme
                                        .labelSmall
                                        ?.copyWith(
                                          color: Theme.of(context)
                                              .colorScheme
                                              .onSurface
                                              .withOpacity(0.58),
                                        ),
                                  ),
                                ],
                              ),
                            ),
                            Icon(
                              selected
                                  ? Icons.radio_button_checked_rounded
                                  : Icons.radio_button_off_rounded,
                              color: selected
                                  ? Theme.of(context).colorScheme.primary
                                  : Theme.of(context)
                                      .colorScheme
                                      .onSurface
                                      .withOpacity(0.35),
                            ),
                          ],
                        ),
                      ),
                    ),
                  ),
                );
              },
            ),
          ),
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 6, 20, 12),
            child: Row(
              children: [
                Expanded(
                  child: OutlinedButton(
                    onPressed: () => setState(() => _selected = 'core'),
                    child: const Text('Reset to Core'),
                  ),
                ),
                const SizedBox(width: 10),
                Expanded(
                  child: FilledButton(
                    onPressed: () async {
                      await widget.state.setTheme(_selected);
                      if (context.mounted) Navigator.of(context).pop();
                    },
                    child: const Text('Apply theme'),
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
