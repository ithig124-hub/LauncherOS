// Local fake Strava server and Worker stub for development only.
// It uses fake test credentials and is not a real Strava endpoint.
// Run: node mock_service/strava_fake_server.mjs   (default http://localhost:8788)
import http from 'node:http';
import crypto from 'node:crypto';

const port = Number(process.env.PORT || 8788);
const baseUrl = `http://localhost:${port}`;
const FAKE_CLIENT_ID = 'fake-strava-client-id';
const REDIRECT_URI = 'dualcoreconnect://strava-callback';

const claims = new Map();
const tokens = new Map();
const uploads = new Map();
const uploadsByExternal = new Map();
const activities = new Map();
let nextUpload = 1000;
let nextActivity = 900001;
let nextToken = 1;

function sendJson(res, status, value) {
  const body = JSON.stringify(value);
  res.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': Buffer.byteLength(body),
    'Cache-Control': 'no-store',
    'Access-Control-Allow-Origin': '*',
  });
  res.end(body);
}

function readBody(req) {
  return new Promise((resolve) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
  });
}

function issueTokens(refreshToken = null) {
  const n = nextToken++;
  const access = `fake-access-${n}`;
  const refresh = refreshToken || `fake-refresh-${n}`;
  tokens.set(access, true);
  return {
    token_type: 'Bearer',
    access_token: access,
    refresh_token: refresh,
    expires_at: Math.floor(Date.now() / 1000) + 6 * 3600,
    expires_in: 6 * 3600,
    athlete: { id: 12345, firstname: 'Fake', lastname: 'Athlete' },
  };
}

function s256(verifier) {
  return crypto.createHash('sha256').update(verifier).digest('base64url');
}

function fieldFromMultipart(raw, name) {
  const re = new RegExp(`name="${name}"\\r?\\n(?:[^\\r\\n]*\\r?\\n)*\\r?\\n([\\s\\S]*?)\\r?\\n--`, 'm');
  const m = re.exec(raw);
  return m ? m[1] : '';
}

function fileFromMultipart(raw) {
  const m = /filename="([^"]+)"[^\r]*\r?\n(?:[^\r\n]*\r?\n)*\r?\n([\s\S]*?)\r?\n--/.exec(raw);
  return m ? { filename: m[1], content: m[2] } : null;
}

function authorized(req) {
  const header = req.headers.authorization || '';
  if (!header.startsWith('Bearer ')) return false;
  const token = header.slice(7).trim();
  return tokens.has(token);
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url || '/', baseUrl);

  if (req.method === 'OPTIONS') {
    res.writeHead(204, {
      'Access-Control-Allow-Origin': '*',
      'Access-Control-Allow-Methods': 'GET, POST, OPTIONS',
      'Access-Control-Allow-Headers': 'Content-Type, Accept, Authorization',
    });
    res.end();
    return;
  }

  if (req.method === 'GET' && url.pathname === '/health') {
    sendJson(res, 200, { ok: true, fake: true });
    return;
  }

  if (req.method === 'GET' && url.pathname === '/oauth/start') {
    const redirectUri = url.searchParams.get('redirect_uri') || '';
    const state = url.searchParams.get('state') || '';
    const challenge = url.searchParams.get('code_challenge') || '';
    if (redirectUri !== REDIRECT_URI || !state || !challenge || url.searchParams.get('code_challenge_method') !== 'S256') {
      sendJson(res, 400, { error: 'bad_oauth_start' });
      return;
    }
    const authorize = new URL(`${baseUrl}/fake-strava/authorize`);
    authorize.searchParams.set('client_id', FAKE_CLIENT_ID);
    authorize.searchParams.set('redirect_uri', redirectUri);
    authorize.searchParams.set('state', state);
    authorize.searchParams.set('code_challenge', challenge);
    authorize.searchParams.set('response_type', 'code');
    authorize.searchParams.set('scope', 'activity:write');
    res.writeHead(302, { Location: authorize.toString() });
    res.end();
    return;
  }

  if (req.method === 'GET' && url.pathname === '/fake-strava/authorize') {
    const q = url.searchParams;
    const html = `<!doctype html><title>Fake Strava Login</title>
<h1>Fake Strava login</h1>
<p>Development stand-in. No real Strava account is used.</p>
<form method="post" action="/fake-strava/approve">
<input type="hidden" name="redirect_uri" value="${q.get('redirect_uri') || ''}">
<input type="hidden" name="state" value="${q.get('state') || ''}">
<input type="hidden" name="code_challenge" value="${q.get('code_challenge') || ''}">
<button type="submit">Authorize</button>
</form>`;
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' });
    res.end(html);
    return;
  }

  if (req.method === 'POST' && url.pathname === '/fake-strava/approve') {
    const body = new URLSearchParams(await readBody(req));
    const redirectUri = body.get('redirect_uri') || '';
    const state = body.get('state') || '';
    const challenge = body.get('code_challenge') || '';
    if (redirectUri !== REDIRECT_URI) {
      sendJson(res, 400, { error: 'bad_redirect_uri' });
      return;
    }
    const code = `fake-code-${crypto.randomBytes(8).toString('hex')}`;
    claims.set(code, { challenge, redirectUri });
    const target = new URL(redirectUri);
    target.searchParams.set('code', code);
    target.searchParams.set('state', state);
    res.writeHead(302, { Location: target.toString() });
    res.end();
    return;
  }

  if (req.method === 'POST' && url.pathname === '/oauth/token') {
    const body = JSON.parse((await readBody(req)) || '{}');
    const claim = claims.get(body.code);
    if (!claim || !body.code_verifier || s256(body.code_verifier) !== claim.challenge) {
      sendJson(res, 400, { error: 'invalid_grant' });
      return;
    }
    if (body.redirect_uri !== REDIRECT_URI) {
      sendJson(res, 400, { error: 'invalid_grant' });
      return;
    }
    claims.delete(body.code);
    sendJson(res, 200, issueTokens());
    return;
  }

  if (req.method === 'POST' && url.pathname === '/oauth/refresh') {
    const body = JSON.parse((await readBody(req)) || '{}');
    const refresh = String(body.refresh_token || '');
    if (!refresh || refresh.startsWith('invalid')) {
      sendJson(res, 400, { error: 'invalid_grant' });
      return;
    }
    sendJson(res, 200, issueTokens(refresh));
    return;
  }

  if (req.method === 'POST' && url.pathname === '/api/v3/uploads') {
    if (!authorized(req)) {
      sendJson(res, 401, { message: 'Authorization Error' });
      return;
    }
    const raw = await readBody(req);
    const externalId = fieldFromMultipart(raw, 'external_id');
    if (!externalId) {
      sendJson(res, 400, { message: 'external_id is required' });
      return;
    }
    let upload = uploadsByExternal.get(externalId);
    if (!upload) {
      const id = nextUpload++;
      const file = fileFromMultipart(raw);
      upload = {
        id,
        id_str: String(id),
        external_id: externalId,
        name: fieldFromMultipart(raw, 'name'),
        activity_type: fieldFromMultipart(raw, 'activity_type'),
        description: fieldFromMultipart(raw, 'description'),
        file: file,
        activity_id: null,
        error: null,
        status: 'Your activity is still being processed.',
      };
      uploads.set(String(id), upload);
      uploadsByExternal.set(externalId, upload);
    }
    sendJson(res, 201, {
      id: upload.id,
      id_str: upload.id_str,
      external_id: upload.external_id,
      status: upload.status,
      activity_id: upload.activity_id,
      error: upload.error,
    });
    return;
  }

  const uploadMatch = url.pathname.match(/^\/api\/v3\/uploads\/([^/]+)$/);
  if (req.method === 'GET' && uploadMatch) {
    if (!authorized(req)) {
      sendJson(res, 401, { message: 'Authorization Error' });
      return;
    }
    const upload = uploads.get(uploadMatch[1]);
    if (!upload) {
      sendJson(res, 404, { message: 'Upload not found' });
      return;
    }
    if (!upload.activity_id) {
      const activityId = nextActivity++;
      upload.activity_id = activityId;
      upload.status = 'Your activity is ready.';
      activities.set(String(activityId), {
        id: activityId,
        external_id: upload.external_id,
        name: upload.name,
        activity_type: upload.activity_type,
        description: upload.description,
        tcx: upload.file ? upload.file.content : '',
      });
    }
    sendJson(res, 200, {
      id: upload.id,
      id_str: upload.id_str,
      external_id: upload.external_id,
      status: upload.status,
      activity_id: upload.activity_id,
      error: upload.error,
    });
    return;
  }

  if (req.method === 'GET' && url.pathname === '/__fake/activities') {
    sendJson(res, 200, { activities: [...activities.values()], uploads: [...uploads.values()] });
    return;
  }

  sendJson(res, 404, { error: 'not_found' });
});

server.listen(port, '0.0.0.0', () => {
  console.log(`Fake Strava server + Worker stub: ${baseUrl}`);
  console.log('OAuth: GET /oauth/start, POST /oauth/token, POST /oauth/refresh');
  console.log('Upload: POST /api/v3/uploads, GET /api/v3/uploads/<id>');
  console.log('Fake credentials are test-only; no real Strava secret is used.');
});
