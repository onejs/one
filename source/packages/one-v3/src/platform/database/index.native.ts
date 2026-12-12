import { Database as SQLiteDatabase } from './database.native'
import { createOpenKeyValue } from './keyValue.native'

export type Database = SQLiteDatabase
export const Database = Object.assign(SQLiteDatabase, {
  openKeyValue: createOpenKeyValue(SQLiteDatabase),
})
