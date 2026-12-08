import { Database as SQLiteDatabase } from './database.native'
import { createOpenKeyValue } from './keyValue.native'

const openKeyValue = createOpenKeyValue(({ name }) => {
  const db = new SQLiteDatabase(name)
  return {
    close: () => db.close(),
    executeSync: (sql, params = []) => ({ rows: db.query(sql).all(...params) }),
  }
})

export type Database = SQLiteDatabase
export const Database = Object.assign(SQLiteDatabase, { openKeyValue })
