import 'package:flutter/material.dart';

import '../data/app_state.dart';
import '../models/catalog_entry.dart';
import '../theme/app_themes.dart';
import '../widgets/common.dart';
import 'os_detail_screen.dart';

class LibraryScreen extends StatefulWidget {
  const LibraryScreen({super.key, required this.state});
  final AppState state;

  @override
  State<LibraryScreen> createState() => _LibraryScreenState();
}

class _LibraryScreenState extends State<LibraryScreen> {
  final TextEditingController _search = TextEditingController();
  String _filter = 'all';
  String _category = 'all';

  @override
  void dispose() {
    _search.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final state = widget.state;
    return StateView(
      state: state,
      builder: (context) {
        final theme = Theme.of(context);
        final spec = AppThemes.byId(state.themeId);
        final categories = <String>{'all'};
        for (final entry in state.library) {
          categories.add(entry.category);
        }
        final allSigned =
            state.library.isNotEmpty && state.library.every((entry) => !entry.isBucketSourced);
        final query = _search.text.trim().toLowerCase();
        final visible = state.library.where((entry) {
          if (_category != 'all' && entry.category != _category) {
            return false;
          }
          final installed = state.installedFor(entry.id) != null;
          if (_filter == 'installed' && !installed) return false;
          if (_filter == 'updates' && !state.updateAvailable(entry)) {
            return false;
          }
          if (query.isEmpty) return true;
          return entry.name.toLowerCase().contains(query) ||
              entry.description.toLowerCase().contains(query) ||
              entry.categoryLabel.toLowerCase().contains(query);
        }).toList(growable: false);

        return RefreshIndicator(
          onRefresh: state.refreshLibrary,
          child: ListView(
            physics: const AlwaysScrollableScrollPhysics(),
            padding: const EdgeInsets.only(bottom: 28),
            children: [
              PageHeading(
                title: 'Library',
                subtitle: 'Stable releases from Full Library/',
                trailing: IconButton.filledTonal(
                  tooltip: 'Refresh catalogue',
                  onPressed: state.refreshing ? null : state.refreshLibrary,
                  icon: state.refreshing
                      ? const SizedBox(
                          width: 18,
                          height: 18,
                          child: CircularProgressIndicator(strokeWidth: 2))
                      : const Icon(Icons.refresh_rounded),
                ),
              ),
              if (state.offline)
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 0, 20, 8),
                  child: SectionCard(
                    margin: EdgeInsets.zero,
                    padding: const EdgeInsets.all(12),
                    child: Row(
                      children: [
                        Icon(Icons.cloud_off_rounded,
                            color: spec.warning, size: 20),
                        const SizedBox(width: 10),
                        Expanded(
                          child: Text(
                            'Offline. Showing cached catalogue from ${formatDateTime(state.catalogueFetchedAt)}.',
                            style: theme.textTheme.bodySmall,
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 2, 20, 8),
                child: TextField(
                  controller: _search,
                  onChanged: (_) => setState(() {}),
                  decoration: const InputDecoration(
                    hintText: 'Search operating systems',
                    prefixIcon: Icon(Icons.search_rounded),
                  ),
                ),
              ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 0, 20, 4),
                child: Wrap(
                  spacing: 8,
                  runSpacing: 4,
                  children: [
                    ChoiceChip(
                      label: const Text('All'),
                      selected: _filter == 'all',
                      onSelected: (_) => setState(() => _filter = 'all'),
                    ),
                    ChoiceChip(
                      label: const Text('Installed'),
                      selected: _filter == 'installed',
                      onSelected: (_) => setState(() => _filter = 'installed'),
                    ),
                    ChoiceChip(
                      label: const Text('Updates'),
                      selected: _filter == 'updates',
                      onSelected: (_) => setState(() => _filter = 'updates'),
                    ),
                  ],
                ),
              ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 0, 20, 8),
                child: DropdownButtonFormField<String>(
                  value: _category,
                  isExpanded: true,
                  menuMaxHeight: 360,
                  decoration: const InputDecoration(
                    labelText: 'Category',
                    contentPadding:
                        EdgeInsets.symmetric(horizontal: 14, vertical: 4),
                  ),
                  items: categories
                      .map(
                        (c) => DropdownMenuItem(
                          value: c,
                          child: Text(c == 'all'
                              ? 'All categories'
                              : _categoryLabel(c)),
                        ),
                      )
                      .toList(growable: false),
                  onChanged: (value) =>
                      setState(() => _category = value ?? 'all'),
                ),
              ),
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 2, 20, 10),
                child: Row(
                  children: [
                    Text(
                      '${visible.length} release${visible.length == 1 ? '' : 's'}',
                      style: theme.textTheme.labelMedium?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.58),
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                    const Spacer(),
                    Icon(Icons.verified_rounded, size: 15, color: spec.success),
                    const SizedBox(width: 5),
                    Flexible(
                      child: Text(
                        allSigned
                            ? 'Signed stable metadata'
                            : 'Bucket metadata · SHA-256 checked',
                        overflow: TextOverflow.ellipsis,
                        style: theme.textTheme.labelSmall?.copyWith(
                          color: theme.colorScheme.onSurface.withOpacity(0.58),
                        ),
                      ),
                    ),
                  ],
                ),
              ),
              if (visible.isEmpty)
                EmptyState(
                  icon: Icons.search_off_rounded,
                  title: state.library.isEmpty
                      ? 'No catalogue yet'
                      : 'No matching releases',
                  message: state.library.isEmpty
                      ? 'Start the local mock service or check the catalogue URL, then refresh.'
                      : 'Try another search, category or filter.',
                  action: state.library.isEmpty
                      ? FilledButton(
                          onPressed:
                              state.refreshing ? null : state.refreshLibrary,
                          child: const Text('Refresh catalogue'),
                        )
                      : null,
                )
              else
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 20),
                  child: LayoutBuilder(
                    builder: (context, constraints) {
                      final width = constraints.maxWidth;
                      if (width >= 720) {
                        return GridView.builder(
                          shrinkWrap: true,
                          physics: const NeverScrollableScrollPhysics(),
                          itemCount: visible.length,
                          gridDelegate:
                              const SliverGridDelegateWithFixedCrossAxisCount(
                            crossAxisCount: 2,
                            mainAxisSpacing: 12,
                            crossAxisSpacing: 12,
                            mainAxisExtent: 208,
                          ),
                          itemBuilder: (context, index) => _OsCard(
                            state: state,
                            entry: visible[index],
                            onTap: () => openScreen(
                              context,
                              OsDetailScreen(
                                  state: state, entry: visible[index]),
                            ),
                          ),
                        );
                      }
                      return Column(
                        children: visible
                            .map(
                              (entry) => Padding(
                                padding: const EdgeInsets.only(bottom: 12),
                                child: _OsCard(
                                  state: state,
                                  entry: entry,
                                  onTap: () => openScreen(
                                    context,
                                    OsDetailScreen(state: state, entry: entry),
                                  ),
                                ),
                              ),
                            )
                            .toList(growable: false),
                      );
                    },
                  ),
                ),
            ],
          ),
        );
      },
    );
  }

  String _categoryLabel(String category) {
    switch (category) {
      case 'sport':
        return 'Sport';
      case 'reading':
        return 'Reading';
      case 'productivity':
        return 'Productivity';
      case 'fitness':
        return 'Fitness';
      case 'games':
        return 'Games';
      case 'explore':
        return 'Explore';
      case 'media':
        return 'Media';
      case 'field':
        return 'Field';
      case 'navigation':
        return 'Navigation';
      case 'utilities':
        return 'Utilities';
      case 'lifestyle':
        return 'Lifestyle';
      default:
        return 'Other';
    }
  }
}

class _OsCard extends StatelessWidget {
  const _OsCard(
      {required this.state, required this.entry, required this.onTap});
  final AppState state;
  final CatalogueEntry entry;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final spec = AppThemes.byId(state.themeId);
    final installed = state.installedFor(entry.id);
    final update = state.updateAvailable(entry);
    final color = categoryColor(entry.category, spec);
    final label = installed == null ? 'Install' : (update ? 'Update' : 'Open');

    return SectionCard(
      margin: EdgeInsets.zero,
      padding: const EdgeInsets.all(14),
      onTap: onTap,
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Container(
                width: 46,
                height: 46,
                alignment: Alignment.center,
                decoration: BoxDecoration(
                  color: color.withOpacity(0.14),
                  borderRadius: BorderRadius.circular(14),
                  border: Border.all(color: color.withOpacity(0.35)),
                ),
                child: Text(
                  entry.name.substring(0, 1).toUpperCase(),
                  style: TextStyle(
                      color: color, fontWeight: FontWeight.w900, fontSize: 20),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Row(
                      children: [
                        Expanded(
                          child: Text(
                            entry.name,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: theme.textTheme.titleMedium
                                ?.copyWith(fontWeight: FontWeight.w900),
                          ),
                        ),
                        if (installed != null)
                          Icon(Icons.check_circle_rounded,
                              color: spec.success, size: 18),
                      ],
                    ),
                    const SizedBox(height: 2),
                    Text(
                      '${entry.categoryLabel} · Stable v${entry.version}',
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: theme.textTheme.labelSmall?.copyWith(
                        color: theme.colorScheme.onSurface.withOpacity(0.58),
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                  ],
                ),
              ),
            ],
          ),
          const SizedBox(height: 10),
          SizedBox(
            height: 54,
            child: Text(
              entry.description,
              maxLines: 3,
              overflow: TextOverflow.ellipsis,
              style: theme.textTheme.bodySmall?.copyWith(
                color: theme.colorScheme.onSurface.withOpacity(0.72),
                height: 1.3,
              ),
            ),
          ),
          const SizedBox(height: 8),
          Row(
            children: [
              Expanded(
                child: Wrap(
                  spacing: 6,
                  runSpacing: 4,
                  children: [
                    StatusPill(
                        label: formatBytes(entry.sizeBytes), color: spec.muted),
                    if (entry.bundledInV2)
                      StatusPill(label: 'V2 build', color: spec.accent),
                    if (update)
                      StatusPill(label: 'Update', color: spec.warning),
                  ],
                ),
              ),
              const SizedBox(width: 8),
              FilledButton(
                onPressed: onTap,
                style: FilledButton.styleFrom(
                  minimumSize: const Size(78, 38),
                  padding: const EdgeInsets.symmetric(horizontal: 14),
                ),
                child: Text(label),
              ),
            ],
          ),
        ],
      ),
    );
  }
}
