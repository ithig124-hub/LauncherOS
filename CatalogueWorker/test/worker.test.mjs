import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';

import worker from '../src/index.js';
import { FakeBucket, bytesFor } from './fake_bucket.mjs';

const sha256 = (bytes) => crypto.createHash('sha256').update(bytes).digest('hex');

function makeBucket({ experimentalManifest = false } = {}) {
  const fusionBytes = bytesFor('FusionOS', 257);
  const weatherBytes = bytesFor('WeatherOS', 131);
  const experimentalBytes = bytesFor('Experimental', 97);
  const objects = {
    'DualCore/Latest/stable.json': JSON.stringify({
      channel: 'stable',
      latest_release: 'DualCore 1.0.1',
      release_path: 'DualCore/Releases/Stable/DualCore 1.0.1/release.json',
    }),
    'DualCore/Latest/experimental.json': JSON.stringify({
      channel: 'experimental',
      latest_release: 'X-001',
      release_path: 'DualCore/Releases/Experimental/X-001/release.json',
    }),
    'DualCore/Releases/Stable/DualCore 1.0.1/release.json': JSON.stringify({
      release: 'DualCore 1.0.1',
      channel: 'stable',
      notes: 'FusionOS 1.0.1 as a LauncherOS module',
      files: [
        {
          filename: 'FusionOS.bin',
          type: 'module',
          component: 'FusionOS',
          version: '1.0.1',
          destination: '/WATCH/bin/FusionOS.bin',
          sha256: sha256(fusionBytes),
          size: fusionBytes.length,
          url: 'FusionOS.bin',
          required: true,
        },
      ],
    }),
    'DualCore/Releases/Stable/DualCore 1.0.1/FusionOS.bin': fusionBytes,
    'Full Library/WeatherOS/release.json': JSON.stringify({
      release: 'WeatherOS 2.0.0',
      channel: 'stable',
      notes: 'Optional weather operating system',
      files: [
        {
          filename: 'WeatherOS.bin',
          type: 'os',
          component: 'WeatherOS',
          version: '2.0.0',
          destination: '/WATCH/bin/WeatherOS.bin',
          sha256: sha256(weatherBytes),
          size: weatherBytes.length,
          url: 'WeatherOS.bin',
          required: true,
        },
      ],
    }),
    'Full Library/WeatherOS/WeatherOS.bin': weatherBytes,
  };
  if (experimentalManifest) {
    objects['DualCore/Releases/Experimental/X-001/release.json'] = JSON.stringify({
      release: 'X-001',
      channel: 'experimental',
      notes: 'Test release that must stay unlisted',
      files: [
        {
          filename: 'Nexus.bin',
          type: 'os',
          component: 'Nexus',
          version: '0.1.0',
          destination: '/WATCH/bin/Nexus.bin',
          sha256: sha256(experimentalBytes),
          size: experimentalBytes.length,
          url: 'Nexus.bin',
          required: true,
        },
      ],
    });
    objects['DualCore/Releases/Experimental/X-001/Nexus.bin'] = experimentalBytes;
  }
  return {
    bucket: new FakeBucket(objects),
    fusionBytes,
    weatherBytes,
    experimentalBytes,
  };
}

function request(bucket, path, init = {}) {
  return worker.fetch(new Request(`https://catalogue.test${path}`, init), { RELEASES: bucket });
}

test('library follows stable.json, adds Full Library, and does not list Experimental', async () => {
  const { bucket } = makeBucket();
  const response = await request(bucket, '/v1/library');
  assert.equal(response.status, 200);
  assert.match(response.headers.get('etag'), /^"[a-f0-9]{64}"$/);
  assert.equal(response.headers.get('cache-control'), 'public, max-age=60');

  const body = await response.json();
  assert.equal(body.schema_version, 1);
  assert.equal(body.source, 'dualcore-bucket');
  assert.equal(body.stable_release, 'DualCore 1.0.1');
  assert.equal(body.channels.stable.available, true);
  assert.equal(body.channels.experimental.available, false);
  assert.equal(body.channels.experimental.reason, 'release manifest not found');

  assert.deepEqual(body.entries.map((e) => e.id), ['fusionos', 'weatheros']);
  const fusion = body.entries.find((e) => e.id === 'fusionos');
  assert.equal(fusion.name, 'FusionOS');
  assert.equal(fusion.version, '1.0.1');
  assert.equal(fusion.artifact, 'DualCore/Releases/Stable/DualCore 1.0.1/FusionOS.bin');
  assert.equal(fusion.artifact_name, 'FusionOS.bin');
  assert.equal(fusion.sha256, sha256(bytesFor('FusionOS', 257)));
  assert.equal(fusion.size_bytes, 257);
  assert.equal(fusion.download_url, '/v1/download/fusionos/1.0.1');
  assert.equal(fusion.source, 'dualcore-bucket');
  assert.equal(fusion.bundled_in_v2, true);
  assert.equal(fusion.release_notes, 'FusionOS 1.0.1 as a LauncherOS module');

  const weather = body.entries.find((e) => e.id === 'weatheros');
  assert.equal(weather.artifact, 'Full Library/WeatherOS/WeatherOS.bin');
  assert.equal(weather.download_url, '/v1/download/weatheros/2.0.0');
  assert.equal(weather.bundled_in_v2, false);
  assert.equal(body.entries.some((e) => e.name === 'Nexus' || e.channel !== 'stable'), false);
});

test('Experimental manifest is never listed even when it exists', async () => {
  const { bucket } = makeBucket({ experimentalManifest: true });
  const response = await request(bucket, '/v1/library');
  assert.equal(response.status, 200);
  const body = await response.json();
  assert.equal(body.channels.experimental.available, true);
  assert.equal(body.channels.experimental.release, 'X-001');
  assert.equal(body.entries.some((e) => e.id === 'nexus' || e.name === 'Nexus'), false);
  assert.equal(body.entries.length, 2);
});

test('library and entry routes answer conditional ETag requests with 304', async () => {
  const { bucket } = makeBucket();
  const first = await request(bucket, '/v1/library');
  const libraryEtag = first.headers.get('etag');
  const cached = await request(bucket, '/v1/library', {
    headers: { 'if-none-match': libraryEtag },
  });
  assert.equal(cached.status, 304);
  assert.equal(await cached.text(), '');

  const entry = await request(bucket, '/v1/library/fusionos');
  assert.equal(entry.status, 200);
  const entryEtag = entry.headers.get('etag');
  const entryBody = await entry.json();
  assert.equal(entryBody.id, 'fusionos');
  const cachedEntry = await request(bucket, '/v1/library/fusionos', {
    headers: { 'if-none-match': entryEtag },
  });
  assert.equal(cachedEntry.status, 304);

  const missing = await request(bucket, '/v1/library/missing');
  assert.equal(missing.status, 404);
  const experimental = await request(bucket, '/v1/library/nexus');
  assert.equal(experimental.status, 404);
});

test('download supports full body, Range, suffix Range, 416 and 304', async () => {
  const { bucket, fusionBytes } = makeBucket();

  const full = await request(bucket, '/v1/download/fusionos/1.0.1');
  assert.equal(full.status, 200);
  assert.equal(full.headers.get('accept-ranges'), 'bytes');
  assert.equal(full.headers.get('content-length'), String(fusionBytes.length));
  assert.equal(full.headers.get('etag'), `"${sha256(bytesFor('FusionOS', 257))}"`);
  assert.deepEqual(new Uint8Array(await full.arrayBuffer()), fusionBytes);

  const partial = await request(bucket, '/v1/download/fusionos/1.0.1', {
    headers: { Range: 'bytes=0-15' },
  });
  assert.equal(partial.status, 206);
  assert.equal(partial.headers.get('content-range'), `bytes 0-15/${fusionBytes.length}`);
  assert.equal(partial.headers.get('content-length'), '16');
  assert.deepEqual(new Uint8Array(await partial.arrayBuffer()), fusionBytes.slice(0, 16));

  const openEnded = await request(bucket, '/v1/download/fusionos/1.0.1', {
    headers: { Range: 'bytes=200-' },
  });
  assert.equal(openEnded.status, 206);
  assert.equal(
    openEnded.headers.get('content-range'),
    `bytes 200-${fusionBytes.length - 1}/${fusionBytes.length}`,
  );
  assert.deepEqual(
    new Uint8Array(await openEnded.arrayBuffer()),
    fusionBytes.slice(200),
  );

  const suffix = await request(bucket, '/v1/download/fusionos/1.0.1', {
    headers: { Range: 'bytes=-8' },
  });
  assert.equal(suffix.status, 206);
  assert.equal(
    suffix.headers.get('content-range'),
    `bytes ${fusionBytes.length - 8}-${fusionBytes.length - 1}/${fusionBytes.length}`,
  );
  assert.deepEqual(
    new Uint8Array(await suffix.arrayBuffer()),
    fusionBytes.slice(-8),
  );

  const invalid = await request(bucket, '/v1/download/fusionos/1.0.1', {
    headers: { Range: 'bytes=9999-' },
  });
  assert.equal(invalid.status, 416);
  assert.equal(invalid.headers.get('content-range'), `bytes */${fusionBytes.length}`);

  const notModified = await request(bucket, '/v1/download/fusionos/1.0.1', {
    headers: { 'If-None-Match': `"${sha256(bytesFor('FusionOS', 257))}"` },
  });
  assert.equal(notModified.status, 304);

  const wrongVersion = await request(bucket, '/v1/download/fusionos/9.9.9');
  assert.equal(wrongVersion.status, 404);
  const experimental = await request(bucket, '/v1/download/nexus/0.1.0');
  assert.equal(experimental.status, 404);
  const fullLibrary = await request(bucket, '/v1/download/weatheros/2.0.0');
  assert.equal(fullLibrary.status, 200);
});

test('Worker is read-only and reads only through the bucket binding', async () => {
  const { bucket } = makeBucket();
  for (const method of ['POST', 'PUT', 'PATCH', 'DELETE']) {
    const response = await request(bucket, '/v1/library', { method });
    assert.equal(response.status, 405);
    const body = await response.json();
    assert.equal(body.error, 'method_not_allowed');
  }
  await request(bucket, '/v1/library');
  assert.ok(bucket.calls.length > 0);
  assert.equal(bucket.calls.every((call) => call.op === 'get' || call.op === 'list'), true);
  assert.equal('put' in bucket, false);
  assert.equal('delete' in bucket, false);
  assert.equal(typeof bucket.get, 'function');
  assert.equal(typeof bucket.list, 'function');

  const missingBinding = await worker.fetch(
    new Request('https://catalogue.test/v1/library'),
    {},
  );
  assert.equal(missingBinding.status, 500);
  assert.equal((await missingBinding.json()).error, 'bucket_not_bound');
});

test('missing stable pointer returns 503 and unsafe manifest paths are ignored', async () => {
  const empty = new FakeBucket();
  const unavailable = await request(empty, '/v1/library');
  assert.equal(unavailable.status, 503);
  assert.equal((await unavailable.json()).error, 'catalogue_unavailable');

  const { bucket } = makeBucket();
  const unsafe = new FakeBucket({
    'DualCore/Latest/stable.json': JSON.stringify({
      channel: 'stable',
      latest_release: 'Bad 1.0.0',
      release_path: 'DualCore/Releases/Stable/Bad/release.json',
    }),
    'DualCore/Releases/Stable/Bad/release.json': JSON.stringify({
      release: 'Bad 1.0.0',
      channel: 'stable',
      notes: 'Unsafe path test',
      files: [
        {
          filename: 'Evil.bin',
          component: 'Evil',
          version: '1.0.0',
          sha256: sha256(bytesFor('evil', 32)),
          size: 32,
          url: '../../Experimental/X-001/Nexus.bin',
        },
      ],
    }),
  });
  const response = await request(unsafe, '/v1/library');
  assert.equal(response.status, 200);
  const body = await response.json();
  assert.equal(body.entries.length, 0);
  assert.equal(body.channels.stable.available, true);
  assert.equal(body.warnings.some((warning) => warning.includes('Invalid file entry')), true);
});
