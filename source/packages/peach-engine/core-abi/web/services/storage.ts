import { Database } from 'bun:sqlite'
import { mkdirSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'

// cold-path localStorage (bun:sqlite) + sessionStorage (in-memory) for the Duo Bun AOT host.
export function resolveProfileStorageDir(): string {
  const dir =
    process.env.PEACH_PROFILE_STORAGE_DIR ??
    (process.env.PEACH_APP_HOME
      ? join(process.env.PEACH_APP_HOME, 'desktop/profile-data/default')
      : join(homedir(), '.peach/desktop/profile-data/default'))
  mkdirSync(dir, { recursive: true })
  return dir
}

class SqliteStorage {
  private db: Database | null = null

  private ensure(): Database {
    if (this.db) return this.db
    const file = join(resolveProfileStorageDir(), 'storage.sqlite')
    const db = new Database(file, { create: true })
    db.exec('PRAGMA journal_mode = WAL;')
    db.exec('CREATE TABLE IF NOT EXISTS kv (key TEXT PRIMARY KEY, value TEXT NOT NULL);')
    this.db = db
    return db
  }

  get length(): number {
    const row = this.ensure()
      .query<{ n: number }, []>('SELECT COUNT(*) AS n FROM kv')
      .get()
    return row ? row.n : 0
  }

  key(index: number): string | null {
    if (!Number.isInteger(index) || index < 0) return null
    const row = this.ensure()
      .query<{ key: string }, [number]>(
        'SELECT key FROM kv ORDER BY rowid LIMIT 1 OFFSET ?',
      )
      .get(index)
    return row ? row.key : null
  }

  getItem(key: string): string | null {
    const row = this.ensure()
      .query<{ value: string }, [string]>('SELECT value FROM kv WHERE key = ?')
      .get(String(key))
    return row ? row.value : null
  }

  setItem(key: string, value: string): void {
    this.ensure()
      .query(
        'INSERT INTO kv (key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value',
      )
      .run(String(key), String(value))
  }

  removeItem(key: string): void {
    this.ensure().query('DELETE FROM kv WHERE key = ?').run(String(key))
  }

  clear(): void {
    this.ensure().exec('DELETE FROM kv')
  }

  keys(): string[] {
    return this.ensure()
      .query<{ key: string }, []>('SELECT key FROM kv ORDER BY rowid')
      .all()
      .map((row) => row.key)
  }
}

class MemoryStorage {
  private map = new Map<string, string>()

  get length(): number {
    return this.map.size
  }

  key(index: number): string | null {
    if (!Number.isInteger(index) || index < 0 || index >= this.map.size) return null
    let i = 0
    for (const k of this.map.keys()) {
      if (i++ === index) return k
    }
    return null
  }

  getItem(key: string): string | null {
    const v = this.map.get(String(key))
    return v === undefined ? null : v
  }

  setItem(key: string, value: string): void {
    this.map.set(String(key), String(value))
  }

  removeItem(key: string): void {
    this.map.delete(String(key))
  }

  clear(): void {
    this.map.clear()
  }

  keys(): string[] {
    return [...this.map.keys()]
  }
}

function wrapStorage(backend: SqliteStorage | MemoryStorage): object {
  return new Proxy(backend, {
    get(target, prop, receiver) {
      if (typeof prop === 'string' && !(prop in target)) {
        const value = target.getItem(prop)
        return value === null ? undefined : value
      }
      const value = Reflect.get(target, prop, receiver)
      return typeof value === 'function' ? value.bind(target) : value
    },
    set(target, prop, value) {
      if (typeof prop === 'string' && !(prop in target)) {
        target.setItem(prop, String(value))
        return true
      }
      return Reflect.set(target, prop, value)
    },
    deleteProperty(target, prop) {
      if (typeof prop === 'string' && !(prop in target)) {
        target.removeItem(prop)
        return true
      }
      return Reflect.deleteProperty(target, prop)
    },
    ownKeys(target) {
      return target.keys()
    },
    getOwnPropertyDescriptor(target, prop) {
      if (typeof prop === 'string' && target.getItem(prop) !== null) {
        return {
          configurable: true,
          enumerable: true,
          value: target.getItem(prop),
          writable: true,
        }
      }
      return Reflect.getOwnPropertyDescriptor(target, prop)
    },
  })
}

export function installStorageService(): void {
  if (!('localStorage' in globalThis)) {
    Object.defineProperty(globalThis, 'localStorage', {
      value: wrapStorage(new SqliteStorage()),
      configurable: true,
      writable: true,
    })
  }
  if (!('sessionStorage' in globalThis)) {
    Object.defineProperty(globalThis, 'sessionStorage', {
      value: wrapStorage(new MemoryStorage()),
      configurable: true,
      writable: true,
    })
  }
}
