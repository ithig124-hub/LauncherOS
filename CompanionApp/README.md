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
records with Strava upload states, SportOS daily stats deduplication, and the
five-destination app shell.

## SportOS daily stats

SportOS writes one JSON stats log per local day to
`/WATCH/Sync/sportos/sportos-YYYY-MM-DD.json` and a copy to
`/WATCH/Sync/outbox/`. LauncherOS can refresh that outbox copy on boot. The app
accepts the same log more than once and stores it once by `log_id`. The watch
CSV files in `/WATCH/workouts/` are unchanged. The contract has the schema.

## Phase 3 boundary

The settings entry, activity record schema and upload states are present. The
Strava OAuth client, upload client and fake Strava server are not built yet.
