import {
  changedColumn,
  droppedTable,
  parseApplicationMigrationStatement,
  sqliteMigrationSql,
} from './migrationStatements'
import { createTable, identifier, snapshot } from './sql'
import type { DataSchema } from './schema'

type Scalar = string | number | bigint | Uint8Array | null
type Row = Record<string, unknown>
type Awaitable<T> = T | PromiseLike<T>

type Driver = {
  exec(sql: string, params?: Scalar[]): Awaitable<unknown>
  query(sql: string, params?: Scalar[]): Awaitable<readonly Row[]>
}

type PreparedDatabase = {
  exec(sql: string): unknown
  prepare(sql: string): {
    all(...params: Scalar[]): readonly Row[]
    run(...params: Scalar[]): unknown
  }
}

type DurableStorage = {
  sql: { exec(sql: string, ...params: Scalar[]): { toArray(): Row[] } }
  transactionSync<T>(work: () => T): T
  sync(): Promise<void>
}

type Database = Driver | PreparedDatabase | DurableStorage

export type ApplicationMigration = {
  name: string
  sql: string
  replaces?: readonly string[]
  migrate?: (driver: Driver) => Awaitable<void>
}

type Seed = Record<string, readonly Row[]> | ((driver: Driver) => Awaitable<void>)

type Operation = { sql: string; params?: Scalar[]; read?: boolean; migration?: string }
type Work = Generator<
  Operation | ((driver: Driver) => Awaitable<void>),
  void,
  readonly Row[]
>

function toDriver(db: Database): Driver {
  if ('sql' in db) {
    return {
      exec: (sql, params = []) => {
        db.sql.exec(sql, ...params).toArray()
      },
      query: (sql, params = []) => db.sql.exec(sql, ...params).toArray(),
    }
  }
  if ('prepare' in db) {
    return {
      exec: (sql, params) =>
        params?.length ? db.prepare(sql).run(...params) : db.exec(sql),
      query: (sql, params = []) => db.prepare(sql).all(...params),
    }
  }
  return db
}

function thenable<T>(result: T | PromiseLike<T>): result is PromiseLike<T> {
  return (
    result !== null &&
    (typeof result === 'object' || typeof result === 'function') &&
    'then' in result &&
    typeof result.then === 'function'
  )
}

function runStatement(driver: Driver, operation: Operation) {
  const { sql, params, migration } = operation
  if (!migration) return driver.exec(sql, params)
  const failure = (error: unknown): never => {
    throw new Error(
      `applying migration ${migration} failed: ${error instanceof Error ? error.message : String(error)}`,
      { cause: error },
    )
  }
  try {
    const result = driver.exec(sql, params)
    return thenable(result) ? Promise.resolve(result).catch(failure) : result
  } catch (error) {
    failure(error)
  }
}

function execute(driver: Driver, work: Work, requireSync = false): void | Promise<void> {
  function next(rows: readonly Row[]): void | Promise<void> {
    let step = work.next(rows)
    while (!step.done) {
      const operation = step.value
      if (typeof operation !== 'function' && operation.read) {
        const result = driver.query(operation.sql, operation.params)
        if (!thenable(result)) {
          step = work.next(result)
          continue
        }
        if (requireSync)
          throw new Error('Durable Object migrations require synchronous SQLite reads')
        return Promise.resolve(result).then(next)
      }

      const result =
        typeof operation === 'function'
          ? operation(driver)
          : runStatement(driver, operation)
      if (thenable(result)) {
        if (requireSync) {
          void Promise.resolve(result).catch(() => {})
          throw new Error('Durable Object migrate.ts must run synchronously')
        }
        return Promise.resolve(result).then(() => next([]))
      }
      step = work.next([])
    }
  }
  return next([])
}

const transactions = new WeakSet<Database>()

async function transaction(db: Database, work: Work, suspendForeignKeys = false) {
  if (transactions.has(db))
    throw new Error('a migration is already running on this database')
  transactions.add(db)
  let active = true
  const sqlite = toDriver(db)
  const driver: Driver = {
    exec(sql, params) {
      if (!active) throw new Error('migration transaction ended')
      return sqlite.exec(sql, params)
    },
    query(sql, params) {
      if (!active) throw new Error('migration transaction ended')
      return sqlite.query(sql, params)
    },
  }
  try {
    if ('sql' in db) {
      const foreignKeys = () =>
        db.sql.exec('PRAGMA foreign_keys').toArray()[0]?.foreign_keys
      const suspend = suspendForeignKeys && foreignKeys() === 1
      if (suspend) db.sql.exec('PRAGMA foreign_keys = OFF').toArray()
      try {
        if (suspend && foreignKeys() !== 0) {
          throw new Error('could not suspend SQLite foreign keys before migration')
        }
        return db.transactionSync(() => {
          execute(driver, work, true)
        })
      } finally {
        if (suspend) {
          // workerd ignores the second pragma change before the storage write settles.
          await db.sync()
          db.sql.exec('PRAGMA foreign_keys = ON').toArray()
          if (foreignKeys() !== 1)
            throw new Error('could not restore SQLite foreign keys')
        }
      }
    }

    const foreignKeys =
      suspendForeignKeys &&
      (await driver.query('PRAGMA foreign_keys'))[0]?.foreign_keys === 1
    if (foreignKeys) await driver.exec('PRAGMA foreign_keys = OFF')
    try {
      if (
        foreignKeys &&
        (await driver.query('PRAGMA foreign_keys'))[0]?.foreign_keys !== 0
      ) {
        throw new Error('could not suspend SQLite foreign keys before migration')
      }
      await driver.exec('BEGIN IMMEDIATE')
      try {
        await execute(driver, work)
        await driver.exec('COMMIT')
      } catch (error) {
        await driver.exec('ROLLBACK')
        throw error
      }
    } finally {
      if (foreignKeys) await driver.exec('PRAGMA foreign_keys = ON')
    }
  } finally {
    active = false
    transactions.delete(db)
  }
}

const breakpoint = '--> statement-breakpoint'
const foreignKeyPragma = /^PRAGMA\s+foreign_keys\s*=/i
const normalType = (value: unknown) =>
  String(value).trim().toLowerCase().replaceAll(/\s+/g, ' ')

function* apply(
  migrations: readonly ApplicationMigration[],
  tableName: string,
  seed?: Seed,
  validate?: (driver: Driver) => Awaitable<void>,
  ownsForeignKeys = false,
): Work {
  const ledger = identifier(tableName)
  yield {
    sql: `CREATE TABLE IF NOT EXISTS ${ledger} (name TEXT PRIMARY KEY, "appliedAt" INTEGER NOT NULL)`,
  }
  const applied = new Set(
    (yield { sql: `SELECT name FROM ${ledger}`, read: true }).map((row) => row.name),
  )
  const pending: string[] = []
  const syncIndexes = new Map<string, { sql: string; table: string }>()
  for (const migration of migrations) {
    if (applied.has(migration.name)) continue
    if (
      !migration.replaces?.length ||
      !migration.replaces.every((name) => applied.has(name))
    ) {
      for (const source of migration.sql.split(breakpoint)) {
        const statement = parseApplicationMigrationStatement(source)
        const {
          sql,
          migrateIfColumnType,
          skipIfTableMissing,
          skipIfColumnExists,
          skipIfColumnMissing,
        } = statement
        if (!sql || (ownsForeignKeys && foreignKeyPragma.test(sql))) continue
        if (
          !sql
            .split('\n')
            .some((line) => line.trim() && !line.trimStart().startsWith('--'))
        )
          continue
        if (
          skipIfTableMissing &&
          !(yield {
            sql: `PRAGMA table_info(${identifier(skipIfTableMissing)})`,
            read: true,
          }).length
        )
          continue
        if (migrateIfColumnType) {
          const { table, column, declaredType } = migrateIfColumnType
          const rows = yield {
            sql: `PRAGMA table_info(${identifier(table)})`,
            read: true,
          }
          if (
            !rows.some(
              (row) =>
                row.name === column && normalType(row.type) === normalType(declaredType),
            )
          )
            continue
        }
        const changed = changedColumn(sql)
        const condition = skipIfColumnExists ?? skipIfColumnMissing ?? changed
        if (condition) {
          const rows = yield {
            sql: `PRAGMA table_info(${identifier(condition.table)})`,
            read: true,
          }
          const hasColumn = rows.some((row) => row.name === condition.column)
          if (
            skipIfColumnMissing || (!skipIfColumnExists && changed?.drop)
              ? !hasColumn
              : hasColumn
          )
            continue
        }
        const dropped = droppedTable(sql)
        const affectedTable = dropped ?? (changed?.drop ? changed.table : undefined)
        if (affectedTable) {
          const column = changed?.drop ? changed.column : undefined
          const indexes = yield {
            sql: `SELECT indexes.name, indexes.sql FROM sqlite_schema AS indexes
              WHERE indexes.type = 'index' AND indexes.tbl_name = ?1
                AND indexes.name GLOB '_*_sync_*'${
                  column
                    ? ' AND EXISTS (SELECT 1 FROM pragma_index_info(indexes.name) WHERE name = ?2)'
                    : ''
                }`,
            params: column ? [affectedTable, column] : [affectedTable],
            read: true,
          }
          for (const index of indexes) {
            if (
              typeof index.name !== 'string' ||
              typeof index.sql !== 'string' ||
              !/^_[A-Za-z0-9]+_sync_/.test(index.name)
            )
              continue
            syncIndexes.set(index.name, { sql: index.sql, table: affectedTable })
            if (column) yield { sql: `DROP INDEX ${identifier(index.name)}` }
          }
        }
        yield { sql: sqliteMigrationSql(sql), migration: migration.name }
      }
      if (migration.migrate) yield migration.migrate
    }
    applied.add(migration.name)
    pending.push(migration.name)
  }
  for (const index of syncIndexes.values()) {
    if (
      !(yield { sql: `PRAGMA table_info(${identifier(index.table)})`, read: true }).length
    )
      continue
    yield { sql: sqliteMigrationSql(index.sql) }
  }
  if (validate) yield validate
  for (const name of pending) {
    yield {
      sql: `INSERT INTO ${ledger} (name, "appliedAt") VALUES (?1, ?2)`,
      params: [name, Date.now()],
    }
  }
  if (typeof seed === 'function') yield seed
  else if (seed) {
    for (const [name, rows] of Object.entries(seed)) {
      for (const row of rows) {
        const entries = Object.entries(row).filter(([, value]) => value !== undefined)
        if (!entries.length) continue
        const columns = entries.map(([key]) => identifier(key)).join(', ')
        const params = entries.map(([, value]): Scalar => {
          if (value instanceof Date) return value.getTime()
          if (typeof value === 'boolean') return Number(value)
          if (
            typeof value === 'string' ||
            typeof value === 'number' ||
            typeof value === 'bigint' ||
            value === null ||
            value instanceof Uint8Array
          )
            return value
          return JSON.stringify(value)
        })
        yield {
          sql: `INSERT INTO ${identifier(name)} (${columns}) VALUES (${params.map((_, index) => `?${index + 1}`).join(', ')}) ON CONFLICT DO NOTHING`,
          params,
        }
      }
    }
  }
}

function* checkForeignKeys(work: Work): Work {
  yield* work
  const issues = yield { sql: 'PRAGMA foreign_key_check', read: true }
  if (issues.length)
    throw new Error(
      `migration violated SQLite foreign keys: ${JSON.stringify(issues[0])}`,
    )
}

export async function migrate(
  db: Database,
  {
    migrations,
    seed,
    tableName = '_app_migrations',
  }: {
    migrations: readonly ApplicationMigration[]
    seed?: Seed
    tableName?: string
  },
): Promise<void> {
  const suspendForeignKeys = migrations.some((migration) =>
    migration.sql
      .split(breakpoint)
      .some((source) => droppedTable(parseApplicationMigrationStatement(source).sql)),
  )
  const work = apply(
    [...migrations].sort((a, b) => a.name.localeCompare(b.name)),
    tableName,
    seed,
    undefined,
    true,
  )
  await transaction(
    db,
    suspendForeignKeys ? checkForeignKeys(work) : work,
    suspendForeignKeys,
  )
}

export async function applyMigrations(
  driver: Driver,
  migrations: readonly ApplicationMigration[],
  options: { tableName: string; validate?: (driver: Driver) => Awaitable<void> },
): Promise<void> {
  await execute(driver, apply(migrations, options.tableName, undefined, options.validate))
}

function* addMissing(schema: DataSchema): Work {
  for (const table of Object.values(snapshot(schema).tables)) {
    yield { sql: createTable(table) }
    const rows = yield {
      sql: `PRAGMA table_info(${identifier(table.name)})`,
      read: true,
    }
    const existing = new Set(rows.map((row) => String(row.name).toLowerCase()))
    for (const column of Object.values(table.columns)) {
      if (existing.has(column.name.toLowerCase())) continue
      if (!column.additive || table.primaryKey.includes(column.name)) {
        throw new Error(`${table.name}.${column.name} requires a generated migration`)
      }
      yield {
        sql: `ALTER TABLE ${identifier(table.name)} ADD COLUMN ${identifier(column.name)} ${column.definition}`,
      }
    }
    for (const sql of Object.values(table.indexes)) yield { sql }
  }
}

export function convergeInTransaction(db: Driver, schema: DataSchema): void {
  execute(db, addMissing(schema), true)
}

export async function converge(db: Database, schema: DataSchema): Promise<void> {
  await transaction(db, addMissing(schema))
}
