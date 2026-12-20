# Strava OAuth Worker (stub)

This small Cloudflare Worker design keeps the Strava client id and client
secret out of the companion app, the watch and the repository.

## Flow

1. The app opens `GET /oauth/start` in the system browser with:
   `redirect_uri`, `state`, `code_challenge` and `code_challenge_method=S256`.
2. The Worker adds `STRAVA_CLIENT_ID` and redirects to Strava.
3. Strava redirects to the app callback
   `dualcoreconnect://strava-callback?code=...&state=...`.
4. The app checks `state`, keeps the PKCE verifier on the phone, and posts
   `{ code, code_verifier, redirect_uri }` to `POST /oauth/token`.
5. The Worker adds `STRAVA_CLIENT_ID` and `STRAVA_CLIENT_SECRET`, calls
   Strava's token endpoint and returns the token response unchanged.
6. Before upload, the app refreshes an expired token with
   `POST /oauth/refresh` and `{ refresh_token }`.

The Worker does not store tokens. It does not log codes, tokens or secrets.
The app stores each user's tokens only in the phone's secure storage. The watch
never receives a Strava password, token, client id or client secret.

## Secrets for the owner to add

The real client id and secret do not exist yet. Add them in Cloudflare, not in
a file:

```bash
cd StravaWorker
npx wrangler secret put STRAVA_CLIENT_ID
npx wrangler secret put STRAVA_CLIENT_SECRET
# Optional; this is the default:
npx wrangler secret put STRAVA_REDIRECT_URI
```

Set `STRAVA_REDIRECT_URI` to `dualcoreconnect://strava-callback` unless the app
callback changes in `CompanionApp/lib/config/app_config.dart`.

Deploy after adding the secrets:

```bash
npx wrangler deploy
```

Then set the one app setting to the Worker URL:

```bash
flutter run --dart-define=STRAVA_WORKER_URL=https://<worker>.<account>.workers.dev
```

## Endpoints

| Method | Path | Purpose |
| --- | --- | --- |
| `GET` | `/oauth/start` | Validates PKCE start request and redirects to Strava. |
| `POST` | `/oauth/token` | Exchanges code + verifier for tokens; adds client secret. |
| `POST` | `/oauth/refresh` | Refreshes an access token; adds client secret. |
| `GET` | `/health` | Simple readiness check. |

## Rules

- No Strava client id or secret is stored in `CompanionApp/`, `V2/` or `docs/`.
- The app never sends the client secret.
- The watch never talks to Strava. It only marks a finished session and shows
  its state.
- Uploads use the user's access token against Strava's public upload API. The
  app sends `external_id = session log_id` so a retry cannot make a second
  activity.
