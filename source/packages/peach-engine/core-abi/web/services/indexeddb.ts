import { Database } from 'bun:sqlite'
import { join } from 'node:path'
import { resolveProfileStorageDir } from './storage'

// cold-path IndexedDB implementation backed by bun:sqlite (WAL).
let idbSqlite: Database | null = null

function db(): Database {
  if (idbSqlite) return idbSqlite
  const instance = new Database(join(resolveProfileStorageDir(), 'indexeddb.sqlite'), {
    create: true,
  })
  instance.exec(`
    PRAGMA journal_mode = WAL;
    CREATE TABLE IF NOT EXISTS databases (
      name TEXT PRIMARY KEY,
      version INTEGER NOT NULL
    );
    CREATE TABLE IF NOT EXISTS stores (
      db TEXT NOT NULL,
      name TEXT NOT NULL,
      key_path TEXT,
      auto_increment INTEGER NOT NULL DEFAULT 0,
      next_id INTEGER NOT NULL DEFAULT 1,
      PRIMARY KEY (db, name)
    );
    CREATE TABLE IF NOT EXISTS indexes (
      db TEXT NOT NULL,
      store TEXT NOT NULL,
      name TEXT NOT NULL,
      key_path TEXT NOT NULL,
      unique_flag INTEGER NOT NULL DEFAULT 0,
      multi_entry INTEGER NOT NULL DEFAULT 0,
      PRIMARY KEY (db, store, name)
    );
    CREATE TABLE IF NOT EXISTS records (
      db TEXT NOT NULL,
      store TEXT NOT NULL,
      key_json TEXT NOT NULL,
      value_json TEXT NOT NULL,
      PRIMARY KEY (db, store, key_json)
    );
  `)
  idbSqlite = instance
  return instance
}

function compareKeys(a: unknown, b: unknown): number {
  const rank = (v: unknown): number => {
    if (typeof v === 'number') return 1
    if (v instanceof Date) return 2
    if (typeof v === 'string') return 3
    if (v instanceof ArrayBuffer || ArrayBuffer.isView(v)) return 4
    if (Array.isArray(v)) return 5
    return 6
  }
  const ra = rank(a)
  const rb = rank(b)
  if (ra !== rb) return ra < rb ? -1 : 1
  if (typeof a === 'number' && typeof b === 'number') return a < b ? -1 : a > b ? 1 : 0
  if (a instanceof Date && b instanceof Date) {
    const ta = a.getTime()
    const tb = b.getTime()
    return ta < tb ? -1 : ta > tb ? 1 : 0
  }
  if (typeof a === 'string' && typeof b === 'string') return a < b ? -1 : a > b ? 1 : 0
  if (Array.isArray(a) && Array.isArray(b)) {
    const len = Math.min(a.length, b.length)
    for (let i = 0; i < len; i++) {
      const c = compareKeys(a[i], b[i])
      if (c !== 0) return c
    }
    return a.length < b.length ? -1 : a.length > b.length ? 1 : 0
  }
  const sa = JSON.stringify(a) ?? ''
  const sb = JSON.stringify(b) ?? ''
  return sa < sb ? -1 : sa > sb ? 1 : 0
}

function readKeyPath(value: unknown, keyPath: string | string[]): unknown {
  if (Array.isArray(keyPath)) return keyPath.map((p) => readKeyPath(value, p))
  let current: unknown = value
  for (const segment of keyPath.split('.')) {
    if (current === null || current === undefined || typeof current !== 'object')
      return undefined
    current = Reflect.get(current, segment)
  }
  return current
}

class DuoKeyRange {
  readonly lower: unknown
  readonly upper: unknown
  readonly lowerOpen: boolean
  readonly upperOpen: boolean

  constructor(lower: unknown, upper: unknown, lowerOpen: boolean, upperOpen: boolean) {
    this.lower = lower
    this.upper = upper
    this.lowerOpen = lowerOpen
    this.upperOpen = upperOpen
  }

  includes(key: unknown): boolean {
    if (this.lower !== undefined) {
      const c = compareKeys(key, this.lower)
      if (c < 0 || (c === 0 && this.lowerOpen)) return false
    }
    if (this.upper !== undefined) {
      const c = compareKeys(key, this.upper)
      if (c > 0 || (c === 0 && this.upperOpen)) return false
    }
    return true
  }

  static only(value: unknown): DuoKeyRange {
    return new DuoKeyRange(value, value, false, false)
  }
  static lowerBound(lower: unknown, open = false): DuoKeyRange {
    return new DuoKeyRange(lower, undefined, open, false)
  }
  static upperBound(upper: unknown, open = false): DuoKeyRange {
    return new DuoKeyRange(undefined, upper, false, open)
  }
  static bound(
    lower: unknown,
    upper: unknown,
    lowerOpen = false,
    upperOpen = false,
  ): DuoKeyRange {
    return new DuoKeyRange(lower, upper, lowerOpen, upperOpen)
  }
}

class DuoEventTarget {
  private listeners = new Map<string, Set<(event: unknown) => void>>()

  addEventListener(type: string, listener: (event: unknown) => void): void {
    let set = this.listeners.get(type)
    if (!set) {
      set = new Set()
      this.listeners.set(type, set)
    }
    set.add(listener)
  }

  removeEventListener(type: string, listener: (event: unknown) => void): void {
    this.listeners.get(type)?.delete(listener)
  }

  dispatchEvent(event: {
    type: string
    target?: unknown
    oldVersion?: number
    newVersion?: number
  }): boolean {
    const handler = Reflect.get(this, 'on' + event.type)
    if (typeof handler === 'function') handler.call(this, event)
    const set = this.listeners.get(event.type)
    if (set) {
      for (const listener of [...set]) listener.call(this, event)
    }
    return true
  }
}

class DuoIDBRequest<T = unknown> extends DuoEventTarget {
  result: T | undefined = undefined
  error: Error | null = null
  readyState: 'pending' | 'done' = 'pending'
  source: unknown = null
  transaction: DuoIDBTransaction | null = null
  onsuccess: ((event: { type: string; target: DuoIDBRequest<T> }) => void) | null = null
  onerror: ((event: { type: string; target: DuoIDBRequest<T> }) => void) | null = null

  _resolve(value: T): void {
    queueMicrotask(() => {
      this.result = value
      this.readyState = 'done'
      this.dispatchEvent({ type: 'success', target: this })
    })
  }

  _reject(err: Error): void {
    queueMicrotask(() => {
      this.error = err
      this.readyState = 'done'
      this.dispatchEvent({ type: 'error', target: this })
    })
  }
}

class DuoIDBOpenDBRequest extends DuoIDBRequest<DuoIDBDatabase> {
  onupgradeneeded:
    | ((event: {
        type: string
        target: DuoIDBOpenDBRequest
        oldVersion: number
        newVersion: number
      }) => void)
    | null = null
  onblocked: ((event: unknown) => void) | null = null
}

function matchesQuery(key: unknown, query?: unknown): boolean {
  if (query === undefined || query === null) return true
  if (query instanceof DuoKeyRange) return query.includes(key)
  return compareKeys(key, query) === 0
}

class DuoIDBIndex {
  readonly name: string
  readonly keyPath: string | string[]
  readonly unique: boolean
  readonly multiEntry: boolean
  readonly objectStore: DuoIDBObjectStore

  constructor(
    objectStore: DuoIDBObjectStore,
    name: string,
    keyPath: string | string[],
    unique: boolean,
    multiEntry: boolean,
  ) {
    this.objectStore = objectStore
    this.name = name
    this.keyPath = keyPath
    this.unique = unique
    this.multiEntry = multiEntry
  }

  getAll(query?: unknown, count?: number): DuoIDBRequest<unknown[]> {
    const req = new DuoIDBRequest<unknown[]>()
    req.source = this
    req.transaction = this.objectStore.transaction
    const rows = this.objectStore
      ._entries()
      .map((entry) => ({
        idx: readKeyPath(entry.value, this.keyPath),
        value: entry.value,
      }))
      .filter((entry) => entry.idx !== undefined && matchesQuery(entry.idx, query))
      .sort((a, b) => compareKeys(a.idx, b.idx))
      .map((entry) => entry.value)
    req._resolve(count !== undefined ? rows.slice(0, count) : rows)
    return req
  }

  get(query: unknown): DuoIDBRequest<unknown> {
    const req = new DuoIDBRequest<unknown>()
    req.source = this
    req.transaction = this.objectStore.transaction
    const found = this.objectStore
      ._entries()
      .map((entry) => ({
        idx: readKeyPath(entry.value, this.keyPath),
        value: entry.value,
      }))
      .filter((entry) => entry.idx !== undefined && matchesQuery(entry.idx, query))
      .sort((a, b) => compareKeys(a.idx, b.idx))[0]
    req._resolve(found?.value)
    return req
  }
}

class DuoIDBObjectStore {
  readonly name: string
  readonly keyPath: string | string[] | null
  readonly autoIncrement: boolean
  readonly transaction: DuoIDBTransaction
  private readonly dbName: string

  constructor(
    dbName: string,
    name: string,
    keyPath: string | string[] | null,
    autoIncrement: boolean,
    transaction: DuoIDBTransaction,
  ) {
    this.dbName = dbName
    this.name = name
    this.keyPath = keyPath
    this.autoIncrement = autoIncrement
    this.transaction = transaction
  }

  get indexNames(): string[] {
    return db()
      .query<{ name: string }, [string, string]>(
        'SELECT name FROM indexes WHERE db = ? AND store = ? ORDER BY name',
      )
      .all(this.dbName, this.name)
      .map((r) => r.name)
  }

  createIndex(
    name: string,
    keyPath: string | string[],
    options?: { unique?: boolean; multiEntry?: boolean },
  ): DuoIDBIndex {
    db()
      .query(
        'INSERT OR REPLACE INTO indexes (db, store, name, key_path, unique_flag, multi_entry) VALUES (?, ?, ?, ?, ?, ?)',
      )
      .run(
        this.dbName,
        this.name,
        name,
        JSON.stringify(keyPath),
        options?.unique ? 1 : 0,
        options?.multiEntry ? 1 : 0,
      )
    return new DuoIDBIndex(
      this,
      name,
      keyPath,
      Boolean(options?.unique),
      Boolean(options?.multiEntry),
    )
  }

  index(name: string): DuoIDBIndex {
    const row = db()
      .query<
        { key_path: string; unique_flag: number; multi_entry: number },
        [string, string, string]
      >(
        'SELECT key_path, unique_flag, multi_entry FROM indexes WHERE db = ? AND store = ? AND name = ?',
      )
      .get(this.dbName, this.name, name)
    if (!row) throw new Error(`Index ${name} not found in store ${this.name}`)
    return new DuoIDBIndex(
      this,
      name,
      JSON.parse(row.key_path),
      row.unique_flag !== 0,
      row.multi_entry !== 0,
    )
  }

  _entries(): Array<{ key: unknown; value: unknown }> {
    return db()
      .query<{ key_json: string; value_json: string }, [string, string]>(
        'SELECT key_json, value_json FROM records WHERE db = ? AND store = ?',
      )
      .all(this.dbName, this.name)
      .map((r) => ({ key: JSON.parse(r.key_json), value: JSON.parse(r.value_json) }))
      .sort((a, b) => compareKeys(a.key, b.key))
  }

  private resolveWriteKey(value: unknown, explicitKey?: unknown): unknown {
    if (explicitKey !== undefined) return explicitKey
    if (this.keyPath !== null) {
      const extracted = readKeyPath(value, this.keyPath)
      if (extracted !== undefined) return extracted
    }
    if (this.autoIncrement) {
      const row = db()
        .query<{ next_id: number }, [string, string]>(
          'SELECT next_id FROM stores WHERE db = ? AND name = ?',
        )
        .get(this.dbName, this.name)
      const nextId = row ? row.next_id : 1
      db()
        .query('UPDATE stores SET next_id = ? WHERE db = ? AND name = ?')
        .run(nextId + 1, this.dbName, this.name)
      if (typeof this.keyPath === 'string' && value && typeof value === 'object') {
        Reflect.set(value, this.keyPath, nextId)
      }
      return nextId
    }
    throw new Error(`Missing key for object store ${this.name}`)
  }

  put(value: unknown, key?: unknown): DuoIDBRequest<unknown> {
    const req = new DuoIDBRequest<unknown>()
    req.source = this
    req.transaction = this.transaction
    try {
      const resolved = this.resolveWriteKey(value, key)
      db()
        .query(
          'INSERT INTO records (db, store, key_json, value_json) VALUES (?, ?, ?, ?) ON CONFLICT(db, store, key_json) DO UPDATE SET value_json = excluded.value_json',
        )
        .run(this.dbName, this.name, JSON.stringify(resolved), JSON.stringify(value))
      req._resolve(resolved)
    } catch (error) {
      req._reject(error instanceof Error ? error : new Error(String(error)))
    }
    return req
  }

  add(value: unknown, key?: unknown): DuoIDBRequest<unknown> {
    const req = new DuoIDBRequest<unknown>()
    req.source = this
    req.transaction = this.transaction
    try {
      const resolved = this.resolveWriteKey(value, key)
      const keyJson = JSON.stringify(resolved)
      const exists = db()
        .query<{ c: number }, [string, string, string]>(
          'SELECT COUNT(*) AS c FROM records WHERE db = ? AND store = ? AND key_json = ?',
        )
        .get(this.dbName, this.name, keyJson)
      if (exists && exists.c > 0) {
        req._reject(new Error('Key already exists in object store'))
        return req
      }
      db()
        .query(
          'INSERT INTO records (db, store, key_json, value_json) VALUES (?, ?, ?, ?)',
        )
        .run(this.dbName, this.name, keyJson, JSON.stringify(value))
      req._resolve(resolved)
    } catch (error) {
      req._reject(error instanceof Error ? error : new Error(String(error)))
    }
    return req
  }

  get(query: unknown): DuoIDBRequest<unknown> {
    const req = new DuoIDBRequest<unknown>()
    req.source = this
    req.transaction = this.transaction
    if (!(query instanceof DuoKeyRange)) {
      const row = db()
        .query<{ value_json: string }, [string, string, string]>(
          'SELECT value_json FROM records WHERE db = ? AND store = ? AND key_json = ?',
        )
        .get(this.dbName, this.name, JSON.stringify(query))
      req._resolve(row ? JSON.parse(row.value_json) : undefined)
      return req
    }
    const found = this._entries().find((e) => query.includes(e.key))
    req._resolve(found?.value)
    return req
  }

  getAll(query?: unknown, count?: number): DuoIDBRequest<unknown[]> {
    const req = new DuoIDBRequest<unknown[]>()
    req.source = this
    req.transaction = this.transaction
    const list = this._entries()
      .filter((e) => matchesQuery(e.key, query))
      .map((e) => e.value)
    req._resolve(count !== undefined ? list.slice(0, count) : list)
    return req
  }

  getAllKeys(query?: unknown, count?: number): DuoIDBRequest<unknown[]> {
    const req = new DuoIDBRequest<unknown[]>()
    req.source = this
    req.transaction = this.transaction
    const list = this._entries()
      .filter((e) => matchesQuery(e.key, query))
      .map((e) => e.key)
    req._resolve(count !== undefined ? list.slice(0, count) : list)
    return req
  }

  delete(query: unknown): DuoIDBRequest<undefined> {
    const req = new DuoIDBRequest<undefined>()
    req.source = this
    req.transaction = this.transaction
    if (!(query instanceof DuoKeyRange)) {
      db()
        .query('DELETE FROM records WHERE db = ? AND store = ? AND key_json = ?')
        .run(this.dbName, this.name, JSON.stringify(query))
    } else {
      for (const entry of this._entries()) {
        if (query.includes(entry.key)) {
          db()
            .query('DELETE FROM records WHERE db = ? AND store = ? AND key_json = ?')
            .run(this.dbName, this.name, JSON.stringify(entry.key))
        }
      }
    }
    req._resolve(undefined)
    return req
  }

  clear(): DuoIDBRequest<undefined> {
    const req = new DuoIDBRequest<undefined>()
    req.source = this
    req.transaction = this.transaction
    db()
      .query('DELETE FROM records WHERE db = ? AND store = ?')
      .run(this.dbName, this.name)
    req._resolve(undefined)
    return req
  }

  count(query?: unknown): DuoIDBRequest<number> {
    const req = new DuoIDBRequest<number>()
    req.source = this
    req.transaction = this.transaction
    req._resolve(this._entries().filter((e) => matchesQuery(e.key, query)).length)
    return req
  }

  openCursor(
    query?: unknown,
    direction: 'next' | 'prev' = 'next',
  ): DuoIDBRequest<unknown> {
    const req = new DuoIDBRequest<unknown>()
    req.source = this
    req.transaction = this.transaction
    const entries = this._entries().filter((e) => matchesQuery(e.key, query))
    if (direction === 'prev') entries.reverse()
    let index = 0
    const emit = () => {
      if (index >= entries.length) {
        req._resolve(null)
        return
      }
      const entry = entries[index]!
      req._resolve({
        key: entry.key,
        primaryKey: entry.key,
        value: entry.value,
        source: this,
        direction,
        continue: () => {
          index++
          emit()
        },
        advance: (count: number) => {
          index += Math.max(1, count)
          emit()
        },
      })
    }
    emit()
    return req
  }
}

class DuoIDBTransaction extends DuoEventTarget {
  readonly db: DuoIDBDatabase
  readonly mode: string
  readonly objectStoreNames: string[]
  oncomplete: ((event: unknown) => void) | null = null
  onerror: ((event: unknown) => void) | null = null
  onabort: ((event: unknown) => void) | null = null

  constructor(database: DuoIDBDatabase, storeNames: string[], mode: string) {
    super()
    this.db = database
    this.objectStoreNames = storeNames
    this.mode = mode
    queueMicrotask(() => {
      queueMicrotask(() => {
        this.dispatchEvent({ type: 'complete', target: this })
      })
    })
  }

  objectStore(name: string): DuoIDBObjectStore {
    const row = db()
      .query<{ key_path: string | null; auto_increment: number }, [string, string]>(
        'SELECT key_path, auto_increment FROM stores WHERE db = ? AND name = ?',
      )
      .get(this.db.name, name)
    if (!row) throw new Error(`Object store ${name} not found in ${this.db.name}`)
    return new DuoIDBObjectStore(
      this.db.name,
      name,
      row.key_path ? JSON.parse(row.key_path) : null,
      row.auto_increment !== 0,
      this,
    )
  }

  // sqlite has already committed each request by the time it returns
  commit(): void {}

  abort(): void {
    this.dispatchEvent({ type: 'abort', target: this })
  }
}

class DuoIDBDatabase extends DuoEventTarget {
  readonly name: string
  version: number

  constructor(name: string, version: number) {
    super()
    this.name = name
    this.version = version
  }

  get objectStoreNames(): string[] & { contains(name: string): boolean } {
    const names = db()
      .query<{ name: string }, [string]>(
        'SELECT name FROM stores WHERE db = ? ORDER BY name',
      )
      .all(this.name)
      .map((r) => r.name)
    return Object.assign(names, { contains: (target: string) => names.includes(target) })
  }

  createObjectStore(
    name: string,
    options?: { keyPath?: string | string[] | null; autoIncrement?: boolean },
  ): DuoIDBObjectStore {
    const keyPath = options?.keyPath ?? null
    const autoIncrement = Boolean(options?.autoIncrement)
    db()
      .query(
        'INSERT OR REPLACE INTO stores (db, name, key_path, auto_increment, next_id) VALUES (?, ?, ?, ?, 1)',
      )
      .run(
        this.name,
        name,
        keyPath === null ? null : JSON.stringify(keyPath),
        autoIncrement ? 1 : 0,
      )
    const tx = new DuoIDBTransaction(this, [name], 'versionchange')
    return new DuoIDBObjectStore(this.name, name, keyPath, autoIncrement, tx)
  }

  deleteObjectStore(name: string): void {
    db().query('DELETE FROM records WHERE db = ? AND store = ?').run(this.name, name)
    db().query('DELETE FROM indexes WHERE db = ? AND store = ?').run(this.name, name)
    db().query('DELETE FROM stores WHERE db = ? AND name = ?').run(this.name, name)
  }

  transaction(storeNames: string | string[], mode = 'readonly'): DuoIDBTransaction {
    const list = Array.isArray(storeNames) ? storeNames : [storeNames]
    return new DuoIDBTransaction(this, list, mode)
  }

  close(): void {}
}

class DuoIDBFactory {
  open(name: string, version?: number): DuoIDBOpenDBRequest {
    const req = new DuoIDBOpenDBRequest()
    queueMicrotask(() => {
      const existing = db()
        .query<{ version: number }, [string]>(
          'SELECT version FROM databases WHERE name = ?',
        )
        .get(name)
      const oldVersion = existing ? existing.version : 0
      const targetVersion = version ?? (oldVersion > 0 ? oldVersion : 1)
      const database = new DuoIDBDatabase(name, targetVersion)
      req.result = database
      if (targetVersion > oldVersion) {
        db()
          .query(
            'INSERT INTO databases (name, version) VALUES (?, ?) ON CONFLICT(name) DO UPDATE SET version = excluded.version',
          )
          .run(name, targetVersion)
        const tx = new DuoIDBTransaction(database, [], 'versionchange')
        req.transaction = tx
        req.dispatchEvent({
          type: 'upgradeneeded',
          target: req,
          oldVersion,
          newVersion: targetVersion,
        })
      }
      req.readyState = 'done'
      req.dispatchEvent({ type: 'success', target: req })
    })
    return req
  }

  deleteDatabase(name: string): DuoIDBRequest<undefined> {
    const req = new DuoIDBRequest<undefined>()
    db().query('DELETE FROM records WHERE db = ?').run(name)
    db().query('DELETE FROM indexes WHERE db = ?').run(name)
    db().query('DELETE FROM stores WHERE db = ?').run(name)
    db().query('DELETE FROM databases WHERE name = ?').run(name)
    req._resolve(undefined)
    return req
  }

  async databases(): Promise<Array<{ name: string; version: number }>> {
    return db()
      .query<{ name: string; version: number }, []>(
        'SELECT name, version FROM databases ORDER BY name',
      )
      .all()
  }

  cmp(a: unknown, b: unknown): number {
    return compareKeys(a, b)
  }
}

export function installIndexedDBService(): void {
  if (!('indexedDB' in globalThis)) {
    Object.defineProperty(globalThis, 'indexedDB', {
      value: new DuoIDBFactory(),
      configurable: true,
      writable: true,
    })
  }
  if (!('IDBKeyRange' in globalThis)) {
    Object.defineProperty(globalThis, 'IDBKeyRange', {
      value: DuoKeyRange,
      configurable: true,
      writable: true,
    })
  }
}
