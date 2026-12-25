import {
  assertOpen,
  requireKey,
  requireName,
  requireValue,
  type DatabaseKeyValue,
} from './keyValueValidate'
import type { SQLiteRow } from './databaseContract'

const CREATE_TABLE = `CREATE TABLE IF NOT EXISTS one_kv (
  key TEXT PRIMARY KEY NOT NULL,
  value TEXT NOT NULL
)`

export type { DatabaseKeyValue }

type KeyValueConnection = {
  close(): void
  query(sql: string): { all(...values: string[]): SQLiteRow[] }
}

export function createOpenKeyValue(Database: new (path: string) => KeyValueConnection) {
  return function openKeyValue(options: { name: string }): DatabaseKeyValue {
    const name = requireName(options?.name)
    const db = new Database(`one-kv-${name}.sqlite`)
    try {
      db.query(CREATE_TABLE).all()
    } catch (error) {
      db.close()
      throw error
    }
    return createStore(db)
  }
}

function createStore(db: KeyValueConnection): DatabaseKeyValue {
  let closed = false

  function connection(verb: string): KeyValueConnection {
    assertOpen(verb, closed)
    return db
  }

  return Object.freeze({
    getItem(key: string): string | null {
      const db = connection('Database.getItem')
      requireKey('Database.getItem', key)
      const rows = db.query('SELECT value FROM one_kv WHERE key = ?').all(key)
      if (rows.length === 0) return null
      const value = rows[0]?.value
      if (typeof value !== 'string') {
        throw new Error('Database.getItem: stored value is not a string')
      }
      return value
    },
    setItem(key: string, value: string): void {
      const db = connection('Database.setItem')
      requireKey('Database.setItem', key)
      requireValue('Database.setItem', value)
      db.query(
        'INSERT INTO one_kv (key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value',
      ).all(key, value)
    },
    removeItem(key: string): void {
      const db = connection('Database.removeItem')
      requireKey('Database.removeItem', key)
      db.query('DELETE FROM one_kv WHERE key = ?').all(key)
    },
    getAllKeys(): string[] {
      const rows = connection('Database.getAllKeys')
        .query('SELECT key FROM one_kv ORDER BY key')
        .all()
      return rows.map((row) => {
        if (typeof row.key !== 'string') {
          throw new Error('Database.getAllKeys: stored key is not a string')
        }
        return row.key
      })
    },
    clear(): void {
      connection('Database.clear').query('DELETE FROM one_kv').all()
    },
    close(): void {
      if (closed) return
      closed = true
      db.close()
    },
  })
}
