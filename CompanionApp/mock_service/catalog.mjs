import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const privateKey = fs.readFileSync(
  path.join(here, '..', 'test', 'fixtures', 'dev_signing_private_key.pem'),
  'utf8',
);

export function canonical(value) {
  if (Array.isArray(value)) {
    return `[${value.map(canonical).join(',')}]`;
  }
  if (value && typeof value === 'object') {
    const keys = Object.keys(value).sort();
    return `{${keys.map((k) => `${JSON.stringify(k)}:${canonical(value[k])}`).join(',')}}`;
  }
  return JSON.stringify(value);
}

export function artifactBytes(id, version, size) {
  const seed = Buffer.from(`DualCore V1 mock firmware\n${id}\n${version}\n`, 'utf8');
  const out = Buffer.alloc(size);
  for (let i = 0; i < size; i++) {
    out[i] = seed[i % seed.length] ^ ((i * 31 + 7) & 0xff);
  }
  return out;
}

function sha256(bytes) {
  return crypto.createHash('sha256').update(bytes).digest('hex');
}

const featureSets = {
  sport: ['Run, cycle and lap sessions', 'Local session history', 'Manual notes and export'],
  reading: ['Read user-owned books', 'Remember the reading position', 'Offline library on SD'],
  productivity: ['Quick notes on the watch', 'Local storage on SD', 'No account required'],
  fitness: ['Training timers', 'Lap and round history', 'Local training notes'],
  games: ['Offline mini games', 'Button and touch controls', 'No network required'],
  explore: ['Sky and observation tools', 'Offline reference data', 'Session notes'],
  media: ['Local audio playback', 'Playlist metadata', 'Works from the SD card'],
  field: ['Field timers and plans', 'Compact status screens', 'Local logs'],
  navigation: ['Waypoints and bearings', 'Route notes', 'Export coordinates'],
  utilities: ['Small watch utilities', 'Local settings', 'Works without a phone'],
  lifestyle: ['Simple daily counters', 'Local reminders', 'No account required'],
};

function baseEntry(input, { bundledInV2 }) {
  const features = input.features ?? featureSets[input.category] ?? featureSets.utilities;
  const size =
    input.size_bytes ??
    88000 + ((input.id.length * 7919 + input.version.charCodeAt(0) * 311) % 140000);
  const bytes = artifactBytes(input.id, input.version, size);
  return {
    id: input.id,
    name: input.name,
    version: input.version,
    channel: input.channel ?? 'stable',
    published: input.published ?? true,
    device_profiles: input.device_profiles ?? ['dc-v1'],
    min_launcher: input.min_launcher ?? '2.0.0',
    artifact: `Full Library/${input.id}/${input.version}/${input.artifact_name}`,
    artifact_name: input.artifact_name,
    sha256: sha256(bytes),
    size_bytes: size,
    category: input.category,
    description: input.description,
    release_notes: input.release_notes ?? 'Maintenance update and small reliability fixes.',
    features,
    requirements: input.requirements ?? ['DualCore V1', 'Free space on the watch SD card'],
    permissions: input.permissions ?? ['Storage'],
    bundled_in_v2: bundledInV2,
  };
}

const v2 = [
  {
    id: 'astroos', name: 'AstroOS', version: '1.2.0', category: 'explore',
    description: 'Astronomy and sky exploration tools for the watch.',
    release_notes: 'Adds a brighter star list and faster sky search.',
  },
  {
    id: 'bookos', name: 'BookOS', version: '1.4.0', category: 'reading',
    description: 'A small reader for books you own and keep on the SD card.',
    release_notes: 'Improves page memory and line spacing on the 2.06-inch screen.',
  },
  {
    id: 'coffeelings', name: 'Coffeelings', version: '1.0.0', category: 'lifestyle',
    description: 'A light daily mood and habit companion.',
    release_notes: 'First stable Full Library build.',
  },
  {
    id: 'dualcorese', name: 'DualCoreSE', version: '1.0.0', category: 'utilities',
    description: 'System tools and diagnostics for the DualCore V1.',
    release_notes: 'Adds storage and memory summary cards.',
  },
  {
    id: 'exploreros', name: 'ExplorerOS', version: '1.0.0', category: 'explore',
    description: 'Field notes, bearings and short trip logs.',
    release_notes: 'First stable Full Library build.',
  },
  {
    id: 'fusionos', name: 'FusionOS', version: '1.0.0', category: 'utilities',
    description: 'A compact dashboard for watch tools and widgets.',
    release_notes: 'Adds a simple status dashboard.',
  },
  {
    id: 'gpsos', name: 'GPSOS', version: '1.1.0', category: 'navigation',
    description: 'Waypoint and route tools for supported GPS modules.',
    release_notes: 'Improves waypoint import and export.',
  },
  {
    id: 'gameos', name: 'GameOS', version: '2.2.0', category: 'games',
    description: 'Offline mini games for short breaks.',
    release_notes: 'Adds a new card challenge and faster menus.',
  },
  {
    id: 'mentalist', name: 'Mentalist', version: '1.0.0', category: 'lifestyle',
    description: 'Calm focus timers and simple reflection notes.',
    release_notes: 'First stable Full Library build.',
  },
  {
    id: 'noteos', name: 'NoteOS', version: '2.1.0', category: 'productivity',
    description: 'Quick notes that stay on the watch and SD card.',
    release_notes: 'Improves long-note scrolling and save safety.',
  },
  {
    id: 'sportos', name: 'SportOS', version: '5.4.0', category: 'sport',
    description: 'Run, cycle, lap and interval sessions with local logs.',
    release_notes: 'Keeps Bluetooth mode and no-login manual save.',
    features: ['Run, cycle, HIIT and lap modes', 'Local CSV and sync records', 'No account required'],
  },
  {
    id: 'spotifyos', name: 'SpotifyOS', version: '2.0.1', category: 'media',
    description: 'Play local audio and playlist metadata from the SD card.',
    release_notes: 'Improves track list scrolling.',
  },
  {
    id: 'tkdos', name: 'TKDOS', version: '3.0.0', category: 'fitness',
    description: 'Taekwondo practice timers, round logs and belt notes.',
    release_notes: 'Adds a round summary and safer log writes.',
  },
  {
    id: 'tacticalos', name: 'TacticalOS', version: '1.8.0', category: 'field',
    description: 'Field timers, checklists and mission notes.',
    release_notes: 'Adds a low-light status screen.',
  },
  {
    id: 'ultraos', name: 'UltraOS', version: '1.0.0', category: 'utilities',
    description: 'A lightweight power and display toolkit.',
    release_notes: 'First stable Full Library build.',
  },
  {
    id: 'voyageros', name: 'VoyagerOS', version: '1.2.0', category: 'explore',
    description: 'Route notes, trip counters and travel logs.',
    release_notes: 'Improves trip log export.',
  },
  {
    id: 'waypointos', name: 'WaypointOS', version: '1.0.0', category: 'navigation',
    description: 'Save and review waypoints on the watch.',
    release_notes: 'First stable Full Library build.',
  },
];

const optional = [
  ['aichatos', 'AIChatOS', '1.2.0', 'utilities', 'A small local assistant interface for supported builds.'],
  ['ambientos', 'AmbientOS', '1.1.0', 'lifestyle', 'Ambient displays, calm timers and quiet watch faces.'],
  ['batteryos', 'BatteryOS', '1.0.0', 'utilities', 'Battery, power and charging details for the watch.'],
  ['devos', 'DevOS', '1.0.0', 'utilities', 'Small developer tools and local diagnostics.'],
  ['hackos', 'HackOS', '1.0.0', 'utilities', 'A compact toolkit for experiments on the watch.'],
  ['linkos', 'LinkOS', '1.0.0', 'utilities', 'A simple link status and connection screen.'],
  ['mapos', 'MapOS', '1.0.0', 'navigation', 'Offline map tiles and simple route views.'],
  ['mediaos', 'MediaOS', '1.0.0', 'media', 'Local media playback and playlist browsing.'],
  ['minimalos', 'MinimalOS', '1.0.0', 'utilities', 'A quiet minimal interface for basic watch tasks.'],
  ['navos', 'NavOS', '1.0.0', 'navigation', 'Compass, bearing and route helpers.'],
  ['nocturneos', 'NocturneOS', '1.0.0', 'lifestyle', 'Night-friendly displays and sleep notes.'],
  ['pomoos', 'PomoOS', '1.0.0', 'productivity', 'A focused Pomodoro timer with local history.'],
  ['signalos', 'SignalOS', '1.0.0', 'utilities', 'Connection and signal status tools.'],
  ['studyos', 'StudyOS', '1.0.0', 'productivity', 'Study timers, checklists and local notes.'],
  ['textos', 'TextOS', '1.0.0', 'productivity', 'Plain text notes and quick reading.'],
  ['vaultos', 'VaultOS', '1.0.0', 'utilities', 'Local private notes kept on the SD card.'],
  ['weather os', 'WeatherOS', '1.0.0', 'lifestyle', 'Weather notes and offline forecast helpers.'],
];

export const cleanEntries = [
  ...v2.map((item) =>
    baseEntry(
      {
        ...item,
        artifact_name: `${item.name}.bin`,
        requirements: ['DualCore V1', 'LauncherOS 2.0 or newer', 'Free space on the watch SD card'],
      },
      { bundledInV2: true },
    ),
  ),
  ...optional.map(([id, name, version, category, description]) =>
    baseEntry(
      {
        id: id.replace(/\s+/g, ''),
        name,
        version,
        category,
        description,
        artifact_name: `${name}.bin`,
        release_notes: 'Optional stable build from the repository release set.',
        requirements: ['DualCore V1', 'LauncherOS 2.0 or newer', 'Free space on the watch SD card'],
      },
      { bundledInV2: false },
    ),
  ),
];

function sign(entry, signer = privateKey) {
  const unsigned = { ...entry };
  delete unsigned.signature;
  delete unsigned.download_url;
  const signature = crypto.sign(null, Buffer.from(canonical(unsigned)), signer).toString('base64');
  return { ...unsigned, signature, download_url: `/v1/download/${entry.id}/${entry.version}` };
}

export const signedCleanEntries = cleanEntries.map((entry) => sign(entry));

const experimental = sign(
  baseEntry(
    {
      id: 'nexusexperimental', name: 'NexusOS', version: '0.1.0', category: 'utilities',
      channel: 'experimental', description: 'Experimental build. Must never be shown.',
      artifact_name: 'NexusOS.bin',
    },
    { bundledInV2: false },
  ),
);
const unpublished = sign(
  baseEntry(
    {
      id: 'internalbuild', name: 'InternalOS', version: '0.9.0', category: 'utilities',
      published: false, description: 'Unpublished build. Must never be shown.',
      artifact_name: 'InternalOS.bin',
    },
    { bundledInV2: false },
  ),
);
const incompatible = sign(
  baseEntry(
    {
      id: 'futureos', name: 'FutureOS', version: '1.0.0', category: 'utilities',
      device_profiles: ['dc-v2'], description: 'Build for another device profile.',
      artifact_name: 'FutureOS.bin',
    },
    { bundledInV2: false },
  ),
);
const badSignatureBase = sign(
  baseEntry(
    {
      id: 'unsignedos', name: 'UnsignedOS', version: '1.0.0', category: 'utilities',
      description: 'Build with a broken signature. Must never be shown.',
      artifact_name: 'UnsignedOS.bin',
    },
    { bundledInV2: false },
  ),
);
const badSignature = { ...badSignatureBase, signature: 'AAAA' };

export const catalogue = {
  schema_version: 1,
  revision: 1,
  generated_at: '2026-12-20T00:00:00Z',
  entries: signedCleanEntries,
};

export const edgeCatalogue = {
  schema_version: 1,
  revision: 1,
  generated_at: '2026-12-20T00:00:00Z',
  entries: [...signedCleanEntries, experimental, unpublished, incompatible, badSignature],
};

export function findEntry(id, version, entries = signedCleanEntries) {
  return entries.find(
    (entry) =>
      entry.id === id &&
      entry.version === version &&
      entry.channel === 'stable' &&
      entry.published === true &&
      entry.device_profiles.includes('dc-v1'),
  );
}

export function bytesForEntry(entry) {
  return artifactBytes(entry.id, entry.version, entry.size_bytes);
}
