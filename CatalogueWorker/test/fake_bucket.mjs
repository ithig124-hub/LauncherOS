// Local fake R2 bucket binding for Worker tests.
export class FakeBucket {
  constructor(objects = {}) {
    this.objects = new Map();
    this.calls = [];
    const fixedTime = new Date('2026-12-18T14:35:12Z');
    for (const [key, value] of Object.entries(objects)) {
      this.putForTest(key, value, fixedTime);
    }
  }

  putForTest(key, value, uploaded = new Date('2026-12-18T14:35:12Z')) {
    const bytes =
      typeof value === 'string'
        ? new TextEncoder().encode(value)
        : value instanceof Uint8Array
          ? value
          : new Uint8Array(value);
    this.objects.set(key, { bytes, uploaded });
  }

  async get(key, options = {}) {
    this.calls.push({ op: 'get', key, options });
    const item = this.objects.get(key);
    if (!item) return null;
    let body = item.bytes;
    let size = item.bytes.length;
    if (options.range) {
      const { offset, length } = options.range;
      body = item.bytes.slice(offset, offset + length);
      size = body.length;
    }
    return {
      key,
      size: options.range ? item.bytes.length : size,
      uploaded: item.uploaded,
      body,
      async text() {
        return new TextDecoder().decode(item.bytes);
      },
      async json() {
        return JSON.parse(new TextDecoder().decode(item.bytes));
      },
      async arrayBuffer() {
        return item.bytes.buffer.slice(item.bytes.byteOffset, item.bytes.byteOffset + item.bytes.byteLength);
      },
    };
  }

  async head(key) {
    this.calls.push({ op: 'head', key });
    const item = this.objects.get(key);
    if (!item) return null;
    return {
      key,
      size: item.bytes.length,
      uploaded: item.uploaded,
      httpEtag: `"${key.length}"`,
    };
  }

  async list({ prefix = '', cursor, limit = 1000 } = {}) {
    this.calls.push({ op: 'list', prefix, cursor, limit });
    const keys = [...this.objects.keys()].filter((key) => key.startsWith(prefix)).sort();
    const start = cursor ? Number(cursor) : 0;
    const page = keys.slice(start, start + limit);
    const next = start + page.length;
    return {
      objects: page.map((key) => {
        const item = this.objects.get(key);
        return {
          key,
          size: item.bytes.length,
          etag: `"${key.length}"`,
          uploaded: item.uploaded,
        };
      }),
      truncated: next < keys.length,
      cursor: next < keys.length ? String(next) : undefined,
    };
  }
}

export function bytesFor(label, size) {
  const seed = new TextEncoder().encode(`DualCore fake binary ${label}\n`);
  const out = new Uint8Array(size);
  for (let i = 0; i < size; i++) out[i] = seed[i % seed.length] ^ ((i * 31 + 7) & 0xff);
  return out;
}
