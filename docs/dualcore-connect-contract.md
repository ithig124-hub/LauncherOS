# DualCore Connect contract (v4.0 implementation)

This document is the shared contract between the DualCore Connect companion app,
the read-only Full Library service and LauncherOS V2. Catalogue API JSON files
carry `schema_version`; version 1 is the only accepted version in this build.
The real R2 bucket pointer and release manifests keep the shapes documented in
`Real bucket layout` below.

## Names and bundle set

The repository has no "Notion OS". It has **LauncherOS**, so the app uses
LauncherOS and does not show a Notion OS entry.

`V2/LauncherOS` scans `/WATCH/bin` at boot. It does not contain a factory bundle
manifest. `V2/bin` contains the following shipping V2 OS builds. The mock
catalogue marks these as `bundled_in_v2: true`:

- AstroOS, BookOS, Coffeelings, DualCoreSE, ExplorerOS, FusionOS, GPSOS,
  GameOS, Mentalist, NoteOS, SportOS, SpotifyOS, TKDOS, TacticalOS, UltraOS,
  VoyagerOS, WaypointOS.
- LauncherOS itself is the launcher and is not installable through the library.

The repository does not state which of these are factory-installed on every V1
watch. The simulated watch starts with SportOS, NoteOS, BookOS, TKDOS and
GameOS as a test inventory. This is labelled as simulated data in the app. The
factory bundle list still needs owner confirmation before release.

The mock Full Library also has optional builds from the repository's top-level
`Bin files` folder. They are not in `V2/bin`: AIChatOS, AmbientOS, BatteryOS,
DevOS, HackOS, LinkOS, MapOS, MediaOS, MinimalOS, NavOS, NocturneOS, PomoOS,
SignalOS, StudyOS, TextOS, VaultOS and WeatherOS.

## Real bucket layout

The real bucket is `dualcore-releases` with public access on. Its public address
is `https://pub-b1a9a53c99d940cd9b5f760df44239cf.r2.dev`. The catalogue Worker
reads the same objects through the `RELEASES` R2 binding; it never fetches the
public URL.

| Path | Purpose |
| --- | --- |
| `DualCore/Latest/stable.json` | Stable pointer. `{ "channel", "latest_release", "release_path" }`. |
| `DualCore/Latest/experimental.json` | Experimental pointer, same shape. Never listed to normal users. |
| `DualCore/Releases/Stable/<os_id>/` | Shipped release folder; contains `release.json` and its binaries. |
| `DualCore/Releases/Experimental/<os_id>/` | Test release folder; never served by the public catalogue routes. |
| `Full Library/<os_id>/` | Optional OS pack folder with the same `release.json` shape inside. |

Real stable pointer (`DualCore/Latest/stable.json`, 141 bytes):

```json
{
  "channel": "stable",
  "latest_release": "DualCore 1.0.1",
  "release_path": "DualCore/Releases/Stable/DualCore 1.0.1/release.json"
}
```

Real experimental pointer (`DualCore/Latest/experimental.json`, 135 bytes):

```json
{
  "channel": "experimental",
  "latest_release": "X-001",
  "release_path": "DualCore/Releases/Experimental/X-001/release.json"
}
```

Real release manifest (`DualCore/Releases/Stable/DualCore 1.0.1/release.json`):

```json
{
  "release": "DualCore 1.0.1",
  "channel": "stable",
  "notes": "FusionOS 1.0.1 as a LauncherOS module",
  "files": [
    {
      "filename": "FusionOS.bin",
      "type": "module",
      "component": "FusionOS",
      "version": "1.0.1",
      "destination": "/WATCH/bin/FusionOS.bin",
      "sha256": "477c84e6d1a51c3e26e367df0aff5139bbcb583f45fa2cfc3303cf6c3f32ad34",
      "size": 1587680,
      "url": "FusionOS.bin",
      "required": true
    }
  ]
}
```

`url` is relative to the folder that holds `release.json`, so the real file is
`DualCore/Releases/Stable/DualCore 1.0.1/FusionOS.bin`. The manifest has no
Ed25519 signature and no `device_profiles`; the Worker maps it to the catalogue
entry contract below. Stable entries follow `DualCore/Latest/stable.json` only.
Optional OS packs are found under `Full Library/` by looking for `release.json`
files and use the same manifest shape. `Full Library/` is empty at the moment.

The current experimental pointer names `X-001`, but
`DualCore/Releases/Experimental/X-001/release.json` returns 404. The Worker
treats Experimental as unavailable (`channels.experimental.available: false`)
without failing the stable library. Experimental files are never included in
`/v1/library` or served by `/v1/download/...`.

LauncherOS keeps using `Stable/` only. The app never requests `Stable/` or
`Experimental/`; it reads the Worker API below.

## Catalogue API (mock and CatalogueWorker)

Base URL is one setting: `CATALOG_BASE_URL`. The default is the local mock
service at `http://localhost:8787`.

| Route | Result |
| --- | --- |
| `GET /v1/library` | Schema version, revision, generation time and approved entries. Supports `ETag` and `If-None-Match`. |
| `GET /v1/library/<id>` | One approved entry. |
| `GET /v1/download/<id>/<version>` | The approved binary for that exact stable version. Supports `Range`. |

Catalogue response:

The real Worker is in `CatalogueWorker/`. It reads only the `RELEASES` R2
binding and returns ETags. The local mock serves the same routes with signed
development fixtures.

```json
{
  "schema_version": 1,
  "source": "dualcore-bucket",
  "revision": 123456789,
  "generated_at": "2026-12-18T14:35:12Z",
  "stable_release": "DualCore 1.0.1",
  "channels": {
    "stable": { "available": true, "release": "DualCore 1.0.1" },
    "experimental": { "available": false, "release": "X-001", "reason": "release manifest not found" }
  },
  "warnings": [],
  "entries": []
}
```

Entry fields:

| Field | Meaning |
| --- | --- |
| `id`, `name`, `version` | Immutable OS id, display name and stable version. |
| `channel`, `published` | Must both be `stable` and `true` to appear. |
| `device_profiles` | Compatibility list, for example `["dc-v1"]`. |
| `min_launcher` | Oldest LauncherOS version that can commit the package. |
| `artifact`, `artifact_name` | Resolved R2 object key under `DualCore/Releases/Stable/` or `Full Library/`, and safe SD file name ending in `.bin`. |
| `sha256`, `size_bytes` | Binary identity. The app and watch check it before commit. |
| `category`, `description`, `release_notes` | Library and detail text. |
| `features`, `requirements`, `permissions` | Detail lists. |
| `signature` | Base64 Ed25519 signature over the canonical entry. Present on signed mock entries; absent on bucket-derived entries. |
| `source` | `dualcore-bucket` on entries built by `CatalogueWorker` from the real release manifests. |
| `download_url` | Resolved by the app from the base URL. It is not signed. |

The signature covers the entry without `signature` and without `download_url`.
Canonical JSON sorts object keys and keeps array order. The development public
key is in `docs/signing-public-key.pem`. The development private key is only in
`CompanionApp/test/fixtures/` and is never in the app, the watch code or `docs/`.
For `source: dualcore-bucket` entries the app validates the stable fields, safe
bucket path, artifact name, SHA-256 format and size instead of an Ed25519
signature. It still checks the downloaded package SHA-256 before install.

## Install request contract

The app creates one request id for one install. The watch link must write files
on the SD card and must never let the app choose an arbitrary path.

| Path | Purpose |
| --- | --- |
| `/WATCH/DualCore/pending.json` | Queued and downloaded install requests. |
| `/WATCH/DualCore/inventory.json` | Committed optional and bundled entries. |
| `/WATCH/staging/<request_id>.part` | Partial transfer or downloaded package before commit. |
| `/WATCH/bin/<artifact_name>` | Committed `.bin` firmware. |

`pending.json`:

```json
{
  "schema_version": 1,
  "requests": [
    {
      "request_id": "req-1734670000000",
      "os_id": "astroos",
      "name": "AstroOS",
      "version": "1.2.0",
      "sha256": "<64 hex characters>",
      "size_bytes": 98304,
      "artifact_name": "AstroOS.bin",
      "state": "downloaded",
      "updated_at": "2026-12-20T00:00:00Z"
    }
  ]
}
```

Allowed `state` values are `queued`, `downloaded`, `committed` and `failed`.
Only `downloaded` can be committed. The watch checks the size and SHA-256 again
before it moves the file into `/WATCH/bin`.

`inventory.json`:

```json
{
  "schema_version": 1,
  "entries": [
    {
      "os_id": "astroos",
      "name": "AstroOS",
      "version": "1.2.0",
      "sha256": "<64 hex characters>",
      "artifact": "/WATCH/bin/AstroOS.bin",
      "installed_at": "2026-12-20T00:00:00Z",
      "request_id": "req-1734670000000"
    }
  ]
}
```

## LauncherOS V2 mapping

The mapping code lives inline in `V2/LauncherOS/LauncherOS.ino` (namespace
`DualCoreMapping`) and reads `pending.json` and `inventory.json`.

- On boot, and after Settings > Resync SD, LauncherOS calls
  `DualCoreMapping::begin()` before `scan_apps()`.
- A `downloaded` request is verified again, moved from staging to
  `/WATCH/bin`, recorded in `inventory.json`, and removed from pending.
- A queued request stays pending. LauncherOS shows it in the Apps screen under
  **FROM CONNECT** with a waiting label.
- A failed request stays visible with a "check DualCore Connect" label.
- Committed firmware appears in the normal app list. Unknown stable OS ids get a
  generic tile, so LauncherOS does not need a new hardcoded app for each OS.
- LauncherOS, boot and recovery ids are protected. The mapping module refuses
  to commit or overwrite them. LauncherOS does not discover releases, does not
  use `Full Library/`, and keeps its existing `Stable/` update path.

The app's transport interface implements the same handoff. This build ships
with a simulated transport. A real BLE/Wi-Fi watch link must implement the same
methods before hardware installs can work.

## SportOS daily stats logs

SportOS writes one stats log per local day. The existing workout CSV files in
`/WATCH/workouts/` are unchanged.

| Path | Purpose |
| --- | --- |
| `/WATCH/Sync/sportos/sportos-YYYY-MM-DD.json` | SportOS source log for that local day. |
| `/WATCH/Sync/outbox/sportos-YYYY-MM-DD.json` | Copy ready for the companion app. |

- On boot, SportOS opens today's log. If today's file exists, it keeps the
  saved step count and continues that same file.
- SportOS updates today's log every minute, after a workout finishes, on day
  rollover, and when it returns to LauncherOS.
- A new local day writes a new file. The old day is finalized first.
- SportOS writes both the source and the outbox copy. LauncherOS also scans
  `/WATCH/Sync/sportos/` on boot and after Resync SD and refreshes the outbox.
  Either app can therefore make the backup available to the companion app.
- The app accepts the same log again without a duplicate. Storage uses
  `log_id` as the key. An older snapshot never replaces a newer one.

Daily stats log schema:

```json
{
  "schema_version": 1,
  "log_id": "sportos-2026-12-20",
  "device_id": "dc-v1",
  "source": "sportos",
  "day": "2026-12-20",
  "updated_at": "2026-12-20T18:22:00Z",
  "steps": 4321,
  "step_goal": 8000,
  "week_distance_km": 12.500,
  "week_goal_km": 20,
  "xp": 140,
  "level": 2,
  "streak": 3
}
```

`log_id` is `sportos-YYYY-MM-DD`. `day` is the local date on the watch.
`updated_at` is UTC. The app validates `schema_version` 1, `log_id`, the day
format, `updated_at`, and non-negative steps before saving.

## Activity records and Strava upload (phase 3)

Per-session activity records use a stable session log id. The app stores one
`SportSession` row per session log id, and that same id is the Strava
`external_id` dedupe key. The record schema is versioned:

```json
{
  "schema_version": 1,
  "session_id": "<uuid>",
  "device_id": "dc-v1-001",
  "sport": "run",
  "start_utc": "2026-12-20T06:00:00Z",
  "duration_seconds": 1800,
  "distance_m": null,
  "distance_source": "none",
  "notes": "",
  "laps": [
    { "index": 1, "duration_seconds": 300, "distance_m": null, "started_at": "2026-12-20T06:00:00Z" }
  ]
}
```

The app stores an upload state per session: `notLinked`, `notQueued`, `queued`,
`uploading`, `uploaded`, `failed`. The Strava activity id is kept in
`strava_activity_id` and the Strava upload id in `strava_upload_id`.

### Strava login (OAuth with PKCE)

- Each user links their own Strava account in the phone system browser.
- The app uses OAuth 2.0 Authorization Code with PKCE (`S256`) and callback
  `dualcoreconnect://strava-callback`.
- Tokens are stored only in the phone secure storage. Unlink clears only that
  phone's token entry.
- The app has one Strava Worker address setting: `STRAVA_WORKER_URL`.
  Default for local development: `http://localhost:8788`.
- The Worker stub in `StravaWorker/` holds `STRAVA_CLIENT_ID` and
  `STRAVA_CLIENT_SECRET` as Cloudflare secrets and swaps the code or refresh
  token for tokens. No client id or secret is stored in the app, the watch or
  the repository. The real Strava client id and secret are added later by the
  owner.

### Watch sidecar for a finished session

SportOS keeps writing the existing `/WATCH/workouts/*.csv` files unchanged.
After a successful CSV save it also writes a small sidecar:

| Path | Purpose |
| --- | --- |
| `/WATCH/Sync/strava/<log_id>.json` | Finished session metadata, CSV path and upload state. |

Sidecar schema:

```json
{
  "schema_version": 1,
  "log_id": "sportos-20261220_061500_00000042",
  "daily_log_id": "sportos-2026-12-20",
  "csv_path": "/WATCH/workouts/session_20261220_061500_00000042.csv",
  "sport": "RUN",
  "start_utc": "2026-12-20T06:00:00Z",
  "duration_seconds": 1800,
  "state": "ready",
  "updated_at": "2026-12-20T06:30:00Z"
}
```

- `state` is `ready`, `queued`, `uploading`, `uploaded` or `failed`.
- In SportOS, the Tools menu line **Strava via DualCore Connect** shows this
  state. Tapping the line marks the last finished session as `queued`.
- The watch never holds a Strava password, token, client id or secret. It
  never talks to Strava.
- The app writes only the state and Strava activity id back to the sidecar.

### Upload rules

- Upload is off by default. The user turns it on in Settings.
- Wi-Fi only is on by default.
- The app builds TCX from the sidecar, the existing workouts CSV and the
  matching daily stats log (`daily_log_id`). It uses the CSV sport, duration,
  laps and measured distance source. It maps SportOS sport names to Strava
  activity types and TCX sport values.
- The TCX never adds GPS positions, heart rate, or distance when the CSV says
  `not measured` or has no positive distance.
- `log_id` is the dedupe key and Strava `external_id`. A repeated delivery,
  repeat upload, or retry after a lost response must not make a second
  activity. The app keeps the Strava activity id.

### Fake Strava server

`CompanionApp/mock_service/strava_fake_server.mjs` provides the Worker stub
routes and a fake Strava OAuth/upload API on `http://localhost:8788` with
fake-only test credentials. The Flutter tests use a local Dart fake HTTP server
with the same flow.

## Brand and themes

The app uses the Core navy/cobalt/glacier direction and the ten named themes:
Core, Pearl, Abyss, Aurora, Ember, Glacier, Atlas, Terminal, Royal and Nova.
The launcher icon artwork is a code-drawn development mark. Owner approval of
final artwork is still needed before release.
