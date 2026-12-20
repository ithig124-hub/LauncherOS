# CatalogueWorker

Read-only Cloudflare Worker for the `dualcore-releases` R2 bucket. It serves
the companion app catalogue API:

| Route | Result |
| --- | --- |
| `GET /v1/library` | Stable entries from `DualCore/Latest/stable.json` plus optional packs from `Full Library/`. Supports `If-None-Match` and returns `ETag`. |
| `GET /v1/library/<id>` | One stable entry. Supports `ETag` and `If-None-Match`. |
| `GET /v1/download/<id>/<version>` | The binary for that exact stable version. Supports `Range` and `ETag`. |

The Worker has no secrets, no write routes and no write calls. It reads only
through the R2 binding named `RELEASES`.

## Real bucket layout

```text
DualCore/Latest/stable.json
DualCore/Latest/experimental.json
DualCore/Releases/Stable/<release>/release.json
DualCore/Releases/Experimental/<release>/release.json
Full Library/<os_id>/release.json
```

`stable.json` and `experimental.json` shape:

```json
{
  "channel": "stable",
  "latest_release": "DualCore 1.0.1",
  "release_path": "DualCore/Releases/Stable/DualCore 1.0.1/release.json"
}
```

Each `release.json` uses the same shape:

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
      "sha256": "<64 hex characters>",
      "size": 1587680,
      "url": "FusionOS.bin",
      "required": true
    }
  ]
}
```

`url` is relative to the folder that contains `release.json`. The Worker
resolves `DualCore/Releases/Stable/DualCore 1.0.1/FusionOS.bin` from the real
manifest.

- Stable entries follow `DualCore/Latest/stable.json` only.
- Optional packs are found by scanning `Full Library/` for `release.json`
  files. They use the same manifest shape and stay in `Full Library/`.
- Experimental is never listed in `/v1/library` or served by the public
  download route. The Worker only checks whether its release manifest exists.
  The current bucket pointer is `X-001`, whose `release.json` returns 404. The
  Worker treats Experimental as unavailable and still serves the stable library.
- If the stable pointer or stable release manifest is missing, the Worker
  returns HTTP 503.

Reference public bucket address:
`https://pub-b1a9a53c99d940cd9b5f760df44239cf.r2.dev`

## Deploy note (dashboard)

No API keys or secrets are needed.

1. In Cloudflare dashboard, open **Workers & Pages** and create a Worker.
2. Open the Worker editor and paste the contents of `src/index.js` as the
   Worker code. Deploy it.
3. Open **Settings -> Bindings** and add an **R2 bucket** binding:
   - Variable name: `RELEASES`
   - R2 bucket: `dualcore-releases`
4. Save and deploy again. Check:
   - `https://<worker>.<account>.workers.dev/health`
   - `https://<worker>.<account>.workers.dev/v1/library`
5. Point the app at the Worker with the one catalogue setting:

```bash
flutter run --dart-define=CATALOG_BASE_URL=https://<worker>.<account>.workers.dev
```

Alternatively, from this folder with Wrangler:

```bash
npx wrangler deploy
```

`wrangler.toml` already contains the `RELEASES` binding to
`dualcore-releases`. Do not deploy from this repository automatically.

## Local checks

```bash
cd CatalogueWorker
npm test
npm run check
```

The tests use a local fake R2 bucket with the real pointer and manifest shape.
No Cloudflare account is needed.
