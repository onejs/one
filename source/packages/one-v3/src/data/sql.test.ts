import { Database } from 'bun:sqlite'
import { expect, test } from 'bun:test'
import { boolean, createSchema, json, string, table } from './schema'
import { createTable, snapshot } from './sql'

test('column defaults read back as the values they were given', () => {
  const prefs = table('prefs')
    .columns({
      id: string(),
      enabled: boolean().default(true),
      flag: json<boolean>().default(true),
      off: json<boolean>().default(false),
      tags: json<string[]>().default(['a']),
    })
    .primaryKey('id')
  const { tables } = snapshot(createSchema({ tables: [prefs] }))
  const db = new Database(':memory:')
  db.exec(createTable(tables.prefs!))
  db.exec(`INSERT INTO prefs (id) VALUES ('x')`)
  const row = db.query('SELECT enabled, flag, off, tags FROM prefs').get() as {
    enabled: number
    flag: string
    off: string
    tags: string
  }
  expect(row.enabled).toBe(1)
  expect(JSON.parse(row.flag)).toBe(true)
  expect(JSON.parse(row.off)).toBe(false)
  expect(JSON.parse(row.tags)).toEqual(['a'])
})
