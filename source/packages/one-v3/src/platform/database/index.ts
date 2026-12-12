import { bunDatabase } from './builtin'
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

export const Database =
  typeof process !== 'undefined' && process.versions?.bun
    ? Object.assign(bunDatabase(), { openKeyValue })
    : WebDatabase
