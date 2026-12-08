import { openKeyValue } from './keyValue.ts'
import type { SQLiteDatabase } from './databaseContract'

class WebDatabase {
  static openKeyValue = openKeyValue
  exec!: SQLiteDatabase['exec']
  close!: SQLiteDatabase['close']
  prepare!: SQLiteDatabase['prepare']
  query!: SQLiteDatabase['query']
  transaction!: SQLiteDatabase['transaction']
  constructor(_path?: string) {
    throw new Error('SQLite requires a native or Bun runtime')
  }
}

type SQLiteConstructor = new (path?: string) => SQLiteDatabase

type DatabaseConstructor = SQLiteConstructor & { openKeyValue: typeof openKeyValue }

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

const sqliteModule =
  typeof process !== 'undefined' && process.versions?.bun
    ? process.getBuiltinModule('bun:sqlite')
    : undefined
const serverDatabase =
  sqliteModule && 'Database' in sqliteModule && isSQLiteConstructor(sqliteModule.Database)
    ? sqliteModule.Database
    : undefined

export const Database: DatabaseConstructor = serverDatabase
  ? Object.assign(serverDatabase, { openKeyValue })
  : WebDatabase
