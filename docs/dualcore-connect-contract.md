# DualCore Connect contract (v4.0 implementation)

This document is the shared contract between the DualCore Connect companion app,
the read-only Full Library service and LauncherOS V2. Every JSON file below has a
`schema_version` field. Version 1 is the only accepted version in this build.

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

The real catalogue Worker must use `Full Library/` at the bucket root, beside
`Stable/` and `Experimental/`. LauncherOS keeps using `Stable/` only. The app
never requests `Stable/` or `Experimental/`.

## Catalogue API (mock and future Worker)

Base URL is one setting: `CATALOG_BASE_URL`. The default is the local mock
service at `http://localhost:8787`.

| Route | Result |
| --- | --- |
| `GET /v1/library` | Schema version, revision, generation time and approved entries. Supports `ETag` and `If-None-Match`. |
| `GET /v1/library/<id>` | One approved entry. |
| `GET /v1/download/<id>/<version>` | The approved binary for that exact stable version. Supports `Range`. |

Catalogue response:

```json
{
  "schema_version": 1,
  "revision": 1,
  "generated_at": "2026-12-20T00:00:00Z",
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
| `artifact`, `artifact_name` | Object key under `Full Library/` and safe SD file name ending in `.bin`. |
| `sha256`, `size_bytes` | Binary identity. |
| `category`, `description`, `release_notes` | Library and detail text. |
| `features`, `requirements`, `permissions` | Detail lists. |
| `signature` | Base64 Ed25519 signature over the canonical entry. |
| `download_url` | Resolved by the app from the base URL. It is not signed. |

The signature covers the entry without `signature` and without `download_url`.
Canonical JSON sorts object keys and keeps array order. The development public
key is in `docs/signing-public-key.pem`. The development private key is only in
`CompanionApp/test/fixtures/` and is never in the app, the watch code or `docs/`.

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

## Activity records (ready for Strava in phase 3)

Per-session activity records remain ready for SportOS and Strava in phase 3.
The app model and database table are present. The record schema is versioned
and uses a stable UUID:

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
`uploading`, `uploaded`, `failed`. Phase 3 will add the Strava client and fake
OAuth/upload server. No Strava client or credential is in this phase.

## Brand and themes

The app uses the Core navy/cobalt/glacier direction and the ten named themes:
Core, Pearl, Abyss, Aurora, Ember, Glacier, Atlas, Terminal, Royal and Nova.
The launcher icon artwork is a code-drawn development mark. Owner approval of
final artwork is still needed before release.
