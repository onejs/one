import type { SQLiteDatabase } from './databaseContract'

type SQLiteConstructor = new (path?: string) => SQLiteDatabase

function isSQLiteConstructor(value: unknown): value is SQLiteConstructor {
  if (
    typeof value !== 'function' ||
    typeof value.prototype !== 'object' ||
    value.prototype === null
  )
    return false
  return ['exec', 'close', 'prepare', 'query', 'transaction'].every(
    (name) => typeof Reflect.get(value.prototype, name) === 'function',
  )
}

export function bunDatabase(): SQLiteConstructor {
  const sqlite = process.getBuiltinModule('bun:sqlite')
  if (!sqlite || !('Database' in sqlite) || !isSQLiteConstructor(sqlite.Database))
    throw new Error('SQLite requires a native or Bun runtime')
  return sqlite.Database
}
