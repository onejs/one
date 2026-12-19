import { Database } from 'bun:sqlite'
import { expect, test } from 'bun:test'
import { migrate } from './migration'
import { sqliteMigrationSql } from './migrationStatements'

test('adds IF NOT EXISTS once', () => {
  expect(sqliteMigrationSql('CREATE TABLE "note" ("id" TEXT)')).toBe(
    'CREATE TABLE IF NOT EXISTS "note" ("id" TEXT)',
  )
  expect(sqliteMigrationSql('CREATE UNIQUE INDEX "by_title" ON "note" ("title")')).toBe(
    'CREATE UNIQUE INDEX IF NOT EXISTS "by_title" ON "note" ("title")',
  )
  for (const sql of [
    'CREATE TABLE IF NOT EXISTS "note" ("id" TEXT)',
    'CREATE TABLE\n  IF NOT EXISTS "note" ("id" TEXT)',
    'CREATE TABLE  if  not  exists "note" ("id" TEXT)',
    'CREATE INDEX\tIF NOT EXISTS "by_id" ON "note" ("id")',
  ])
    expect(sqliteMigrationSql(sql)).toBe(sql)
})

test('migrate runs a migration that already says IF NOT EXISTS on its own line', async () => {
  const db = new Database(':memory:')
  await migrate(db, {
    migrations: [
      {
        name: '20261219000000000_notes',
        sql: 'CREATE TABLE\n  IF NOT EXISTS "note" (\n  "id" TEXT PRIMARY KEY\n)',
      },
    ],
  })
  expect(db.query("SELECT name FROM sqlite_schema WHERE name = 'note'").all()).toEqual([
    { name: 'note' },
  ])
})
