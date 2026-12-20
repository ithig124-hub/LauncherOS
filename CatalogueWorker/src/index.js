// DualCore Catalogue Worker.
// Read-only Cloudflare Worker over the dualcore-releases R2 bucket binding.
//
// Real bucket layout:
//   DualCore/Latest/stable.json
//     -> { channel, latest_release, release_path }
//   DualCore/Latest/experimental.json
//     -> { channel, latest_release, release_path }  (never listed to users)
//   DualCore/Releases/Stable/<release>/release.json
//   DualCore/Releases/Experimental/<release>/release.json
//   Full Library/<os_id>/release.json  (optional OS packs, same manifest shape)
//
// Release manifest shape:
//   { release, channel, notes, files: [
//       { filename, type, component, version, destination, sha256, size, url, required }
//   ] }
// `url` is relative to the directory that holds release.json.
//
// Routes:
//   GET /v1/library
//   GET /v1/library/<id>
//   GET /v1/download/<id>/<version>  (Range supported)

const STABLE_POINTER_KEY = 'DualCore/Latest/stable.json';
const EXPERIMENTAL_POINTER_KEY = 'DualCore/Latest/experimental.json';
const STABLE_PREFIX = 'DualCore/Releases/Stable/';
const EXPERIMENTAL_PREFIX = 'DualCore/Releases/Experimental/';
const FULL_LIBRARY_PREFIX = 'Full Library/';

function corsHeaders() {
  return {
    'access-control-allow-origin': '*',
    'access-control-allow-methods': 'GET, OPTIONS',
    'access-control-allow-headers': 'Accept, If-None-Match, Range',
  };
}

function jsonResponse(value, status = 200, extraHeaders = {}) {
  const body = JSON.stringify(value);
  return new Response(body, {
    status,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'no-store',
      ...corsHeaders(),
      ...extraHeaders,
    },
  });
}

async function sha256Hex(text) {
  const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text));
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

function etagMatches(header, etag) {
  if (!header) return false;
  const wanted = etag.replace(/^W\//, '');
  return header
    .split(',')
    .map((part) => part.trim().replace(/^W\//, ''))
    .some((part) => part === '*' || part === wanted);
}

function slugify(value) {
  return String(value || '')
    .trim()
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '');
}

function safeRelativeKey(baseManifestKey, relative) {
  if (typeof relative !== 'string') return null;
  const raw = relative.trim();
  if (!raw || raw.startsWith('/') || raw.includes('\\')) return null;
  if (/^[a-z][a-z0-9+.-]*:/i.test(raw)) return null;
  const stack = baseManifestKey.split('/').slice(0, -1).filter(Boolean);
  for (const part of raw.split('/')) {
    if (!part || part === '.') continue;
    if (part === '..') {
      if (stack.length === 0) return null;
      stack.pop();
      continue;
    }
    stack.push(part);
  }
  return stack.length ? stack.join('/') : null;
}

function safeManifestKey(key, prefix) {
  return (
    typeof key === 'string' &&
    key.startsWith(prefix) &&
    !key.includes('\\') &&
    !key.includes('..') &&
    !key.startsWith('/')
  );
}

function safeBinName(name) {
  if (typeof name !== 'string') return null;
  const base = name.trim().split('/').pop() || '';
  if (!base.toLowerCase().endsWith('.bin')) return null;
  if (base.length < 5 || base.length > 96) return null;
  if (base.startsWith('.') || base.includes('..')) return null;
  if (!/^[A-Za-z0-9_. -]+\.bin$/i.test(base)) return null;
  return base;
}

function validSha256(value) {
  return typeof value === 'string' && /^[a-f0-9]{64}$/i.test(value);
}

async function readJsonObject(bucket, key) {
  const object = await bucket.get(key);
  if (!object) return null;
  try {
    const text = await object.text();
    const value = JSON.parse(text);
    if (!value || typeof value !== 'object' || Array.isArray(value)) return null;
    const uploaded = object.uploaded instanceof Date ? object.uploaded : new Date(object.uploaded || 0);
    return { value, uploaded };
  } catch (_) {
    return null;
  }
}

async function listAll(bucket, prefix) {
  const objects = [];
  let cursor;
  do {
    const page = await bucket.list({ prefix, cursor });
    objects.push(...(page.objects || []));
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  return objects;
}

function entryForFile({ file, manifest, manifestKey, scope, manifestUploaded, releaseName }) {
  if (!file || typeof file !== 'object') return null;
  const filename = safeBinName(file.filename);
  if (!filename) return null;
  const relative = typeof file.url === 'string' && file.url.trim() ? file.url.trim() : filename;
  const artifactKey = safeRelativeKey(manifestKey, relative);
  if (!artifactKey) return null;
  const requiredPrefix = scope === 'stable' ? STABLE_PREFIX : FULL_LIBRARY_PREFIX;
  if (!safeManifestKey(artifactKey, requiredPrefix)) return null;

  const rawName = String(file.component || filename.replace(/\.bin$/i, '')).trim();
  const id = slugify(rawName || filename.replace(/\.bin$/i, ''));
  const version = String(file.version || releaseName || '').trim();
  if (!id || !version) return null;
  if (!validSha256(file.sha256)) return null;
  const size = Number(file.size);
  if (!Number.isFinite(size) || size <= 0 || !Number.isInteger(size)) return null;

  const notes = String(manifest.notes || '').trim();
  const description = String(file.description || notes || `${rawName} ${version} from ${releaseName}`).trim();
  return {
    entry: {
      id,
      name: rawName || filename.replace(/\.bin$/i, ''),
      version,
      channel: 'stable',
      published: true,
      device_profiles: Array.isArray(file.device_profiles) && file.device_profiles.length
        ? file.device_profiles.map(String)
        : ['dc-v1'],
      min_launcher: String(file.min_launcher || manifest.min_launcher || '1.0.0'),
      artifact: artifactKey,
      artifact_name: filename,
      sha256: String(file.sha256).toLowerCase(),
      size_bytes: size,
      category: String(file.category || 'utilities'),
      description,
      release_notes: notes,
      features: Array.isArray(file.features) ? file.features.map(String) : [],
      requirements: Array.isArray(file.requirements) ? file.requirements.map(String) : [],
      permissions: Array.isArray(file.permissions) ? file.permissions.map(String) : [],
      download_url: `/v1/download/${id}/${encodeURIComponent(version)}`,
      source: 'dualcore-bucket',
      bundled_in_v2: scope === 'stable',
      release: releaseName,
    },
    uploaded: manifestUploaded,
  };
}

async function buildCatalogue(bucket) {
  const entries = [];
  const warnings = [];
  const seen = new Set();
  let latestUploaded = null;

  function noteUploaded(date) {
    if (!date || Number.isNaN(date.getTime())) return;
    if (!latestUploaded || date.getTime() > latestUploaded.getTime()) latestUploaded = date;
  }

  function addEntry(entry) {
    const key = `${entry.id}@${entry.version}`;
    if (seen.has(key)) {
      warnings.push(`Duplicate entry ignored: ${entry.id} ${entry.version}`);
      return;
    }
    seen.add(key);
    entries.push(entry);
  }

  async function addReleaseManifest({ manifestKey, scope, pointerRelease }) {
    const manifest = await readJsonObject(bucket, manifestKey);
    if (!manifest) {
      warnings.push(`Release manifest not found: ${manifestKey}`);
      return { available: false, reason: 'release manifest not found', release: pointerRelease || '' };
    }
    const value = manifest.value;
    if (String(value.channel || '').toLowerCase() !== 'stable') {
      warnings.push(`Non-stable release manifest ignored: ${manifestKey}`);
      return { available: false, reason: 'release is not stable', release: pointerRelease || '' };
    }
    const releaseName = String(value.release || pointerRelease || manifestKey.split('/').slice(-2, -1)[0] || '').trim();
    noteUploaded(manifest.uploaded);
    const files = Array.isArray(value.files) ? value.files : [];
    for (const file of files) {
      const result = entryForFile({
        file,
        manifest: value,
        manifestKey,
        scope,
        manifestUploaded: manifest.uploaded,
        releaseName,
      });
      if (!result) {
        warnings.push(`Invalid file entry ignored in ${manifestKey}`);
        continue;
      }
      addEntry(result.entry);
    }
    return { available: true, release: releaseName };
  }

  // 1. Stable channel follows DualCore/Latest/stable.json only.
  let stableStatus = { available: false, reason: 'stable pointer not found' };
  const stablePointer = await readJsonObject(bucket, STABLE_POINTER_KEY);
  if (!stablePointer) {
    warnings.push(`Stable pointer not found: ${STABLE_POINTER_KEY}`);
  } else {
    const pointer = stablePointer.value;
    const releasePath = String(pointer.release_path || '').trim();
    const pointerRelease = String(pointer.latest_release || '').trim();
    if (String(pointer.channel || '').toLowerCase() !== 'stable') {
      warnings.push('Stable pointer has the wrong channel.');
      stableStatus = { available: false, reason: 'stable pointer has wrong channel', release: pointerRelease };
    } else if (!safeManifestKey(releasePath, STABLE_PREFIX) || !releasePath.endsWith('/release.json')) {
      warnings.push('Stable pointer release_path is not under DualCore/Releases/Stable/.');
      stableStatus = { available: false, reason: 'invalid stable release_path', release: pointerRelease };
    } else {
      stableStatus = await addReleaseManifest({
        manifestKey: releasePath,
        scope: 'stable',
        pointerRelease,
      });
      if (stableStatus.available && !stableStatus.release) stableStatus.release = pointerRelease;
    }
  }

  // 2. Optional Full Library packs use the same release manifest shape.
  let fullObjects = [];
  try {
    fullObjects = await listAll(bucket, FULL_LIBRARY_PREFIX);
  } catch (_) {
    warnings.push('Full Library listing failed.');
  }
  const fullManifestKeys = fullObjects
    .map((object) => object.key)
    .filter((key) => typeof key === 'string' && key.startsWith(FULL_LIBRARY_PREFIX) && key.endsWith('/release.json'))
    .filter((key) => safeManifestKey(key, FULL_LIBRARY_PREFIX))
    .sort();
  for (const manifestKey of fullManifestKeys) {
    await addReleaseManifest({ manifestKey, scope: 'full', pointerRelease: '' });
  }

  // 3. Experimental is never listed. Read only enough to report availability.
  let experimentalStatus = { available: false, reason: 'experimental pointer not found' };
  const experimentalPointer = await readJsonObject(bucket, EXPERIMENTAL_POINTER_KEY);
  if (experimentalPointer) {
    const pointer = experimentalPointer.value;
    const releasePath = String(pointer.release_path || '').trim();
    const pointerRelease = String(pointer.latest_release || '').trim();
    if (String(pointer.channel || '').toLowerCase() !== 'experimental') {
      experimentalStatus = { available: false, reason: 'experimental pointer has wrong channel', release: pointerRelease };
    } else if (!safeManifestKey(releasePath, EXPERIMENTAL_PREFIX) || !releasePath.endsWith('/release.json')) {
      experimentalStatus = { available: false, reason: 'invalid experimental release_path', release: pointerRelease };
    } else {
      const manifest = await readJsonObject(bucket, releasePath);
      if (!manifest) {
        experimentalStatus = { available: false, reason: 'release manifest not found', release: pointerRelease };
      } else {
        // Do not expose files even when the manifest exists.
        experimentalStatus = { available: true, release: String(manifest.value.release || pointerRelease) };
      }
    }
  }

  entries.sort((a, b) => a.name.toLowerCase().localeCompare(b.name.toLowerCase()) || a.version.localeCompare(b.version));

  const base = {
    schema_version: 1,
    source: 'dualcore-bucket',
    stable_release: stableStatus.release || '',
    channels: {
      stable: stableStatus,
      experimental: experimentalStatus,
    },
    warnings,
    entries,
  };
  const baseJson = JSON.stringify(base);
  const baseHash = await sha256Hex(baseJson);
  const revision = parseInt(baseHash.slice(0, 8), 16) % 1000000000;
  const body = {
    ...base,
    revision,
    generated_at: latestUploaded ? latestUploaded.toISOString() : '1970-01-01T00:00:00Z',
  };
  return body;
}

function parseRange(header, total) {
  const value = String(header || '').trim();
  const match = /^bytes=(\d*)-(\d*)$/.exec(value);
  if (!match) return null;
  const [, rawStart, rawEnd] = match;
  if (!rawStart && !rawEnd) return null;
  if (!rawStart) {
    const suffix = Number(rawEnd);
    if (!Number.isSafeInteger(suffix) || suffix <= 0) return null;
    const start = Math.max(0, total - suffix);
    return { start, end: total - 1 };
  }
  const start = Number(rawStart);
  if (!Number.isSafeInteger(start) || start < 0 || start >= total) return null;
  let end = rawEnd ? Number(rawEnd) : total - 1;
  if (!Number.isSafeInteger(end) || end < start) return null;
  end = Math.min(end, total - 1);
  return { start, end };
}

async function handleLibrary(bucket, request) {
  const catalogue = await buildCatalogue(bucket);
  if (!catalogue.channels.stable.available && catalogue.entries.length === 0) {
    return jsonResponse(
      {
        schema_version: 1,
        error: 'catalogue_unavailable',
        warnings: catalogue.warnings,
        channels: catalogue.channels,
      },
      503,
    );
  }
  const body = JSON.stringify(catalogue);
  const etag = `"${await sha256Hex(body)}"`;
  if (etagMatches(request.headers.get('if-none-match'), etag)) {
    return new Response(null, {
      status: 304,
      headers: {
        ETag: etag,
        'Cache-Control': 'public, max-age=60',
        ...corsHeaders(),
      },
    });
  }
  return new Response(body, {
    status: 200,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'public, max-age=60',
      ETag: etag,
      ...corsHeaders(),
    },
  });
}

async function handleEntry(bucket, id, request) {
  const catalogue = await buildCatalogue(bucket);
  const entry = catalogue.entries.find((item) => item.id === id);
  if (!entry) return jsonResponse({ schema_version: 1, error: 'not_found' }, 404);
  const body = JSON.stringify(entry);
  const etag = `"${await sha256Hex(body)}"`;
  if (etagMatches(request.headers.get('if-none-match'), etag)) {
    return new Response(null, {
      status: 304,
      headers: {
        ETag: etag,
        'Cache-Control': 'public, max-age=60',
        ...corsHeaders(),
      },
    });
  }
  return new Response(body, {
    status: 200,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'public, max-age=60',
      ETag: etag,
      ...corsHeaders(),
    },
  });
}

async function handleDownload(bucket, id, version, request) {
  const catalogue = await buildCatalogue(bucket);
  const entry = catalogue.entries.find((item) => item.id === id && item.version === version);
  if (!entry) return jsonResponse({ schema_version: 1, error: 'not_found' }, 404);

  const total = entry.size_bytes;
  const rangeHeader = request.headers.get('range');
  let range = null;
  if (rangeHeader) {
    range = parseRange(rangeHeader, total);
    if (!range) {
      return new Response(null, {
        status: 416,
        headers: {
          'Content-Range': `bytes */${total}`,
          ...corsHeaders(),
        },
      });
    }
  }

  const etag = `"${entry.sha256}"`;
  if (!range && etagMatches(request.headers.get('if-none-match'), etag)) {
    return new Response(null, {
      status: 304,
      headers: {
        ETag: etag,
        'Cache-Control': 'public, max-age=3600',
        ...corsHeaders(),
      },
    });
  }

  let object;
  try {
    object = range
      ? await bucket.get(entry.artifact, {
          range: { offset: range.start, length: range.end - range.start + 1 },
        })
      : await bucket.get(entry.artifact);
  } catch (_) {
    object = null;
  }
  if (!object) return jsonResponse({ schema_version: 1, error: 'not_found' }, 404);

  const length = range ? range.end - range.start + 1 : total;
  const headers = {
    'Content-Type': 'application/octet-stream',
    'Content-Length': String(length),
    'Accept-Ranges': 'bytes',
    ETag: etag,
    'Cache-Control': 'public, max-age=3600',
    ...corsHeaders(),
  };
  if (range) headers['Content-Range'] = `bytes ${range.start}-${range.end}/${total}`;
  return new Response(object.body, { status: range ? 206 : 200, headers });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);

    if (request.method === 'OPTIONS') {
      return new Response(null, { status: 204, headers: corsHeaders() });
    }
    if (request.method !== 'GET') {
      return jsonResponse(
        { schema_version: 1, error: 'method_not_allowed' },
        405,
        { Allow: 'GET, OPTIONS' },
      );
    }
    if (url.pathname === '/health') {
      return jsonResponse({ ok: true, service: 'dualcore-catalogue' }, 200, corsHeaders());
    }

    const bucket = env && env.RELEASES;
    if (!bucket) {
      return jsonResponse({ schema_version: 1, error: 'bucket_not_bound' }, 500);
    }

    if (url.pathname === '/v1/library') {
      return handleLibrary(bucket, request);
    }

    const entryMatch = /^\/v1\/library\/([a-z0-9_-]+)$/.exec(url.pathname);
    if (entryMatch) {
      return handleEntry(bucket, entryMatch[1], request);
    }

    const downloadMatch = /^\/v1\/download\/([a-z0-9_-]+)\/(.+)$/.exec(url.pathname);
    if (downloadMatch) {
      let version;
      try {
        version = decodeURIComponent(downloadMatch[2]);
      } catch (_) {
        return jsonResponse({ schema_version: 1, error: 'bad_version' }, 400);
      }
      return handleDownload(bucket, downloadMatch[1], version, request);
    }

    return jsonResponse({ schema_version: 1, error: 'not_found' }, 404);
  },
};
