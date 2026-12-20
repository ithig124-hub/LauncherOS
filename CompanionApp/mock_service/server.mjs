import http from 'node:http';
import { bytesForEntry, catalogue, findEntry } from './catalog.mjs';

const port = Number(process.env.PORT || 8787);
const etag = '"mock-rev-1"';

function sendJson(res, status, value, extra = {}) {
  const body = JSON.stringify(value);
  res.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': Buffer.byteLength(body),
    'Access-Control-Allow-Origin': '*',
    'Cache-Control': 'no-store',
    ...extra,
  });
  res.end(body);
}

const server = http.createServer((req, res) => {
  const url = new URL(req.url || '/', `http://${req.headers.host || 'localhost'}`);

  if (req.method === 'OPTIONS') {
    res.writeHead(204, {
      'Access-Control-Allow-Origin': '*',
      'Access-Control-Allow-Methods': 'GET, OPTIONS',
      'Access-Control-Allow-Headers': 'Accept, If-None-Match, Range',
    });
    res.end();
    return;
  }

  if (req.method !== 'GET') {
    sendJson(res, 405, { schema_version: 1, error: 'method_not_allowed' });
    return;
  }

  if (url.pathname === '/v1/library') {
    if (req.headers['if-none-match'] === etag) {
      res.writeHead(304, { ETag: etag, 'Access-Control-Allow-Origin': '*' });
      res.end();
      return;
    }
    sendJson(res, 200, catalogue, { ETag: etag });
    return;
  }

  const libraryMatch = url.pathname.match(/^\/v1\/library\/([a-z0-9_-]+)$/);
  if (libraryMatch) {
    const entry = catalogue.entries.find((item) => item.id === libraryMatch[1]);
    if (!entry) {
      sendJson(res, 404, { schema_version: 1, error: 'not_found' });
      return;
    }
    sendJson(res, 200, entry, { ETag: etag });
    return;
  }

  const downloadMatch = url.pathname.match(/^\/v1\/download\/([a-z0-9_-]+)\/([^/]+)$/);
  if (downloadMatch) {
    const id = downloadMatch[1];
    const version = decodeURIComponent(downloadMatch[2]);
    const entry = findEntry(id, version);
    if (!entry) {
      sendJson(res, 404, { schema_version: 1, error: 'not_found' });
      return;
    }
    const bytes = bytesForEntry(entry);
    const range = req.headers.range;
    if (range) {
      const m = /^bytes=(\d+)-(\d*)$/.exec(range);
      if (!m) {
        res.writeHead(416, {
          'Content-Range': `bytes */${bytes.length}`,
          'Access-Control-Allow-Origin': '*',
        });
        res.end();
        return;
      }
      const start = Number(m[1]);
      const end = m[2] ? Math.min(Number(m[2]), bytes.length - 1) : bytes.length - 1;
      if (start > end || start >= bytes.length) {
        res.writeHead(416, {
          'Content-Range': `bytes */${bytes.length}`,
          'Access-Control-Allow-Origin': '*',
        });
        res.end();
        return;
      }
      const part = bytes.subarray(start, end + 1);
      res.writeHead(206, {
        'Content-Type': 'application/octet-stream',
        'Content-Length': part.length,
        'Content-Range': `bytes ${start}-${end}/${bytes.length}`,
        'Accept-Ranges': 'bytes',
        ETag: `"${entry.sha256}"`,
        'Access-Control-Allow-Origin': '*',
      });
      res.end(part);
      return;
    }
    res.writeHead(200, {
      'Content-Type': 'application/octet-stream',
      'Content-Length': bytes.length,
      'Accept-Ranges': 'bytes',
      ETag: `"${entry.sha256}"`,
      'Access-Control-Allow-Origin': '*',
    });
    res.end(bytes);
    return;
  }

  sendJson(res, 404, { schema_version: 1, error: 'not_found' });
});

server.listen(port, '0.0.0.0', () => {
  console.log(`DualCore mock catalogue: http://localhost:${port}`);
  console.log('Routes: GET /v1/library, /v1/library/<id>, /v1/download/<id>/<version>');
});
