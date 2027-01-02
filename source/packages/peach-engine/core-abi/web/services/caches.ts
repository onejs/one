import { Database } from 'bun:sqlite'
import { join } from 'node:path'
import { resolveProfileStorageDir } from './storage'

// cold-path Web Cache API (caches) backed by bun:sqlite.
let cacheDb: Database | null = null

function db(): Database {
  if (cacheDb) return cacheDb
  const instance = new Database(join(resolveProfileStorageDir(), 'caches.sqlite'), {
    create: true,
  })
  instance.exec(`
    PRAGMA journal_mode = WAL;
    CREATE TABLE IF NOT EXISTS cache_names (
      name TEXT PRIMARY KEY
    );
    CREATE TABLE IF NOT EXISTS cache_entries (
      cache_name TEXT NOT NULL,
      url TEXT NOT NULL,
      method TEXT NOT NULL,
      status INTEGER NOT NULL,
      status_text TEXT NOT NULL,
      headers_json TEXT NOT NULL,
      body BLOB NOT NULL,
      PRIMARY KEY (cache_name, url, method)
    );
  `)
  cacheDb = instance
  return instance
}

function normalizeRequest(input: RequestInfo | URL): { url: string; method: string } {
  if (input instanceof Request) {
    return { url: input.url, method: input.method.toUpperCase() }
  }
  return { url: String(input), method: 'GET' }
}

interface CacheEntry {
  status: number
  status_text: string
  headers_json: string
  body: Uint8Array
}

function rowToResponse(row: CacheEntry): Response {
  const headers: [string, string][] = JSON.parse(row.headers_json)
  return new Response(new Uint8Array(row.body), {
    status: row.status,
    statusText: row.status_text,
    headers,
  })
}

class DuoCache {
  private readonly name: string

  constructor(name: string) {
    this.name = name
  }

  async put(request: RequestInfo | URL, response: Response): Promise<void> {
    const { url, method } = normalizeRequest(request)
    const cloned = response.clone()
    const body = new Uint8Array(await cloned.arrayBuffer())
    const headers: [string, string][] = []
    cloned.headers.forEach((value, key) => headers.push([key, value]))
    db()
      .query(
        `INSERT INTO cache_entries (cache_name, url, method, status, status_text, headers_json, body)
         VALUES (?, ?, ?, ?, ?, ?, ?)
         ON CONFLICT(cache_name, url, method) DO UPDATE SET
           status = excluded.status,
           status_text = excluded.status_text,
           headers_json = excluded.headers_json,
           body = excluded.body`,
      )
      .run(
        this.name,
        url,
        method,
        cloned.status,
        cloned.statusText,
        JSON.stringify(headers),
        body,
      )
  }

  async add(request: RequestInfo | URL): Promise<void> {
    const response = await fetch(request)
    if (!response.ok)
      throw new TypeError(`Cache.add failed with status ${response.status}`)
    await this.put(request, response)
  }

  async addAll(requests: Iterable<RequestInfo | URL>): Promise<void> {
    for (const req of requests) await this.add(req)
  }

  // perf: use the primary key for native artifact lookups. scanning every
  // cached Wasm body for one request made a cold launch quadratic.
  private matching(request?: RequestInfo | URL, options?: CacheQueryOptions) {
    let where = 'cache_name = ?'
    const args = [this.name]
    if (request !== undefined) {
      const { url, method } = normalizeRequest(request)
      if (options?.ignoreSearch) {
        where += " AND substr(url, 1, instr(url || '?', '?') - 1) = ?"
        args.push(url.split('?', 1)[0]!)
      } else {
        where += ' AND url = ?'
        args.push(url)
      }
      if (!options?.ignoreMethod) {
        where += ' AND method = ?'
        args.push(method)
      }
    }
    return { where, args }
  }

  async match(request: RequestInfo | URL, options?: CacheQueryOptions) {
    return (await this.matchAll(request, options))[0]
  }

  async matchAll(request?: RequestInfo | URL, options?: CacheQueryOptions) {
    const { where, args } = this.matching(request, options)
    return db()
      .query<CacheEntry, string[]>(
        'SELECT status, status_text, headers_json, body FROM cache_entries WHERE ' +
          where,
      )
      .all(...args)
      .map(rowToResponse)
  }

  async delete(request: RequestInfo | URL, options?: CacheQueryOptions) {
    if (request === undefined) throw new TypeError('Cache.delete requires a request')
    const { where, args } = this.matching(request, options)
    return (
      db()
        .query('DELETE FROM cache_entries WHERE ' + where)
        .run(...args).changes > 0
    )
  }

  async keys(request?: RequestInfo | URL, options?: CacheQueryOptions) {
    const { where, args } = this.matching(request, options)
    return db()
      .query<{ url: string; method: string }, string[]>(
        'SELECT url, method FROM cache_entries WHERE ' + where,
      )
      .all(...args)
      .map((row) => new Request(row.url, { method: row.method }))
  }
}

class DuoCacheStorage {
  async open(cacheName: string): Promise<DuoCache> {
    db().query('INSERT OR IGNORE INTO cache_names (name) VALUES (?)').run(cacheName)
    return new DuoCache(cacheName)
  }

  async has(cacheName: string): Promise<boolean> {
    const row = db()
      .query<{ name: string }, [string]>('SELECT name FROM cache_names WHERE name = ?')
      .get(cacheName)
    return Boolean(row)
  }

  async delete(cacheName: string): Promise<boolean> {
    db().query('DELETE FROM cache_entries WHERE cache_name = ?').run(cacheName)
    const res = db().query('DELETE FROM cache_names WHERE name = ?').run(cacheName)
    return res.changes > 0
  }

  async keys(): Promise<string[]> {
    return db()
      .query<{ name: string }, []>('SELECT name FROM cache_names ORDER BY name')
      .all()
      .map((row) => row.name)
  }

  async match(
    request: RequestInfo | URL,
    options?: MultiCacheQueryOptions,
  ): Promise<Response | undefined> {
    if (options?.cacheName) {
      if (!(await this.has(options.cacheName))) return undefined
      return new DuoCache(options.cacheName).match(request, options)
    }
    for (const name of await this.keys()) {
      const hit = await new DuoCache(name).match(request, options)
      if (hit) return hit
    }
    return undefined
  }
}

export function installCachesService(): void {
  if (!('caches' in globalThis)) {
    Object.defineProperty(globalThis, 'caches', {
      value: new DuoCacheStorage(),
      configurable: true,
      writable: true,
    })
  }
}
