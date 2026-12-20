// DualCore Connect Strava OAuth Worker (stub design).
//
// The Worker is the only place that holds the Strava client id and client
// secret. The app uses OAuth 2.0 Authorization Code with PKCE:
//   1. App opens GET /oauth/start with redirect_uri, state, code_challenge.
//   2. Worker redirects to Strava with its own client_id (no secret in URL).
//   3. Strava redirects back to the app custom scheme with code and state.
//   4. App posts code + code_verifier to POST /oauth/token.
//   5. App posts refresh_token to POST /oauth/refresh when a token expires.
//
// The Worker never stores or logs tokens, codes, client id or client secret.

const STRAVA_AUTHORIZE_URL = 'https://www.strava.com/oauth/authorize';
const STRAVA_TOKEN_URL = 'https://www.strava.com/oauth/token';
const DEFAULT_REDIRECT_URI = 'dualcoreconnect://strava-callback';

function jsonResponse(value, status = 200, extraHeaders = {}) {
  return new Response(JSON.stringify(value), {
    status,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'no-store',
      ...extraHeaders,
    },
  });
}

function corsHeaders() {
  return {
    'access-control-allow-origin': '*',
    'access-control-allow-methods': 'GET, POST, OPTIONS',
    'access-control-allow-headers': 'Content-Type, Accept',
  };
}

async function readJson(request) {
  try {
    return await request.json();
  } catch (_) {
    return null;
  }
}

async function proxyToken(form) {
  let response;
  try {
    response = await fetch(STRAVA_TOKEN_URL, {
      method: 'POST',
      headers: {
        accept: 'application/json',
        'content-type': 'application/x-www-form-urlencoded',
      },
      body: new URLSearchParams(form).toString(),
    });
  } catch (_) {
    return jsonResponse({ error: 'strava_unreachable' }, 502, corsHeaders());
  }
  const text = await response.text();
  return new Response(text, {
    status: response.status,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'no-store',
      ...corsHeaders(),
    },
  });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);

    if (request.method === 'OPTIONS') {
      return new Response(null, { status: 204, headers: corsHeaders() });
    }

    if (url.pathname === '/health') {
      return jsonResponse({ ok: true, worker: 'dualcore-strava' }, 200, corsHeaders());
    }

    const clientId = env.STRAVA_CLIENT_ID;
    const clientSecret = env.STRAVA_CLIENT_SECRET;
    const redirectUri = env.STRAVA_REDIRECT_URI || DEFAULT_REDIRECT_URI;
    if (!clientId || !clientSecret) {
      return jsonResponse({ error: 'worker_not_configured' }, 500, corsHeaders());
    }

    if (request.method === 'GET' && url.pathname === '/oauth/start') {
      const requestedRedirect = url.searchParams.get('redirect_uri') || '';
      const state = url.searchParams.get('state') || '';
      const challenge = url.searchParams.get('code_challenge') || '';
      const method = url.searchParams.get('code_challenge_method') || '';
      if (requestedRedirect !== redirectUri || !state || !challenge || method !== 'S256') {
        return jsonResponse({ error: 'bad_oauth_start' }, 400, corsHeaders());
      }
      const target = new URL(STRAVA_AUTHORIZE_URL);
      target.searchParams.set('client_id', clientId);
      target.searchParams.set('redirect_uri', redirectUri);
      target.searchParams.set('response_type', 'code');
      target.searchParams.set('approval_prompt', 'auto');
      target.searchParams.set('scope', 'activity:write');
      target.searchParams.set('state', state);
      target.searchParams.set('code_challenge', challenge);
      target.searchParams.set('code_challenge_method', 'S256');
      return Response.redirect(target.toString(), 302);
    }

    if (request.method === 'POST' && url.pathname === '/oauth/token') {
      const body = await readJson(request);
      if (!body || !body.code || !body.code_verifier) {
        return jsonResponse({ error: 'bad_token_request' }, 400, corsHeaders());
      }
      const requestedRedirect = body.redirect_uri || redirectUri;
      if (requestedRedirect !== redirectUri) {
        return jsonResponse({ error: 'bad_redirect_uri' }, 400, corsHeaders());
      }
      return proxyToken({
        client_id: clientId,
        client_secret: clientSecret,
        code: body.code,
        code_verifier: body.code_verifier,
        grant_type: 'authorization_code',
        redirect_uri: redirectUri,
      });
    }

    if (request.method === 'POST' && url.pathname === '/oauth/refresh') {
      const body = await readJson(request);
      if (!body || !body.refresh_token) {
        return jsonResponse({ error: 'bad_refresh_request' }, 400, corsHeaders());
      }
      return proxyToken({
        client_id: clientId,
        client_secret: clientSecret,
        refresh_token: body.refresh_token,
        grant_type: 'refresh_token',
      });
    }

    return jsonResponse({ error: 'not_found' }, 404, corsHeaders());
  },
};
