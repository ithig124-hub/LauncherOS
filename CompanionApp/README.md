# DualCore Connect companion app

Flutter companion for the DualCore V1 watch. It runs on a local mock catalogue
and a simulated watch transport in this phase. The shared contract lives in
[`../docs/dualcore-connect-contract.md`](../docs/dualcore-connect-contract.md).

## Run against the mock catalogue

```bash
cd CompanionApp
flutter pub get
node mock_service/server.mjs          # http://localhost:8787
flutter run                            # Android/iOS emulator or device
```

The default `CATALOG_BASE_URL` is `http://localhost:8787`. On an Android
emulator use `10.0.2.2` to reach the host machine:

```bash
flutter run --dart-define=CATALOG_BASE_URL=http://10.0.2.2:8787
```

The catalogue base URL is kept in one place: `lib/config/app_config.dart`.

`node mock_service/server.mjs` serves `GET /v1/library` (with ETag and 304),
`GET /v1/library/:id`, and `GET /v1/download/:id/:version` (with Range). It
serves stable, published, `dc-v1` entries only. Fixtures are already committed
in `mock_service/fixtures/catalogue.json`. Rebuild them after edits to the mock
data with:

```bash
node mock_service/build_fixtures.mjs
```

That script signs entries with the development Ed25519 key in
`test/fixtures/dev_signing_private_key.pem`. The private key is for test and
mock use only; never add it to the app bundle, the watch code or `docs/`.

## Check

```bash
flutter analyze
flutter test
```

The tests cover catalogue signature/filtering, offline cache fallback, the full
install pipeline, bad-hash rejection, protected systems, SQLite activity
records with Strava upload states, SportOS daily stats deduplication, the full
Strava PKCE + TCX upload path against a fake Strava server, duplicate
`log_id`/lost-response dedupe, token refresh failure, unlink, empty or bad
logs, Wi-Fi-only gating, and the five-destination app shell.

## SportOS daily stats

SportOS writes one JSON stats log per local day to
`/WATCH/Sync/sportos/sportos-YYYY-MM-DD.json` and a copy to
`/WATCH/Sync/outbox/`. LauncherOS can refresh that outbox copy on boot. The app
accepts the same log more than once and stores it once by `log_id`. The watch
CSV files in `/WATCH/workouts/` are unchanged. The contract has the schema.

## Strava upload (phase 3)

Each user links their own Strava account with OAuth PKCE in the system browser.
Tokens stay in the phone secure storage. Unlink clears only that phone's token.
The Strava Worker URL is one setting:

```bash
node mock_service/strava_fake_server.mjs   # fake Worker + fake Strava, port 8788
flutter run --dart-define=STRAVA_WORKER_URL=http://10.0.2.2:8788
```

The Worker stub lives in [`../StravaWorker/`](../StravaWorker/README.md). It
holds the Strava client id and secret as Cloudflare secrets; the real values
are added later by the owner. No Strava secret is in this repository, the app
or the watch.

Upload is off by default and Wi-Fi only is on by default. SportOS keeps the
existing CSV and adds a small sidecar under `/WATCH/Sync/strava/`. Its Tools
menu line **Strava via DualCore Connect** marks the last finished session for
upload and shows its state. The app builds TCX from the sidecar, CSV and daily
stats log, maps sport types, keeps laps/start/duration, and never adds GPS,
heart rate or unmeasured distance. The session `log_id` is the upload dedupe
key and Strava `external_id`; the Strava activity id is stored.

## Phase 3 boundary

The real Strava client id/secret and Cloudflare deployment are still for the
owner. Real BLE/Wi-Fi watch link, hardware verification, and final icon/factory
confirmation are also still open.
