import {
  changedColumn,
  changesMain,
  droppedTable,
  parseApplicationMigrationStatement,
  renamedTable,
  requireBreakpoints,
  sqliteMigrationSql,
  statements,
  withoutNotes,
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
type Work<Result = void> = Generator<
  Operation | ((driver: Driver) => Awaitable<void>),
  Result,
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

function migrationFailure(migration: string, error: unknown) {
  return new Error(
    `applying migration ${migration} failed: ${error instanceof Error ? error.message : String(error)}`,
    { cause: error },
  )
}

function runStatement<T>(
  migration: string | undefined,
  run: () => Awaitable<T>,
): Awaitable<T> {
  if (!migration) return run()
  const failure = (error: unknown): never => {
    throw migrationFailure(migration, error)
  }
  try {
    const result = run()
    return thenable(result) ? Promise.resolve(result).catch(failure) : result
  } catch (error) {
    return failure(error)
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
          : runStatement(operation.migration, () =>
              driver.exec(operation.sql, operation.params),
            )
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
        Number(db.sql.exec('PRAGMA foreign_keys').toArray()[0]?.foreign_keys)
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

    // a driver can return integers as bigint
    const enforced = async () =>
      Number((await driver.query('PRAGMA foreign_keys'))[0]?.foreign_keys)
    const foreignKeys = suspendForeignKeys && (await enforced()) === 1
    if (foreignKeys) await driver.exec('PRAGMA foreign_keys = OFF')
    try {
      if (foreignKeys && (await enforced()) !== 0) {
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
const foreignKeyPragma = /^PRAGMA\s+foreign_keys\s*=\s*\w+[\s;]*$/i
const normalType = (value: unknown) =>
  String(value).trim().toLowerCase().replaceAll(/\s+/g, ' ')

// table_info leaves generated columns out, so a guard on one would read as missing.
// hidden = 1 is a virtual table's internal column.
function* liveColumn(table: string, column: string, main = false): Work<Row | undefined> {
  const [row] = yield {
    sql: `SELECT name, type FROM pragma_table_xinfo(?1${main ? ", 'main'" : ''}) WHERE name = ?2 COLLATE NOCASE AND hidden <> 1`,
    params: [table, column],
    read: true,
  }
  return row
}

// sqlite folds ascii case, but lime sync checks a guard's spelling exactly.
// reject a different spelling during replay before the two can disagree.
function* guardColumn(
  table: string,
  column: string,
  main?: boolean,
): Work<Row | undefined> {
  const row = yield* liveColumn(table, column, main)
  if (row && row.name !== column)
    throw new Error(
      `migration guard for ${table}.${column} must use ${table}.${row.name}`,
    )
  return row
}

// a drop while foreign keys are on runs its cascades, and those leave no violation
// for foreign_key_check. they stay on inside a caller's transaction, where sqlite
// ignores the pragma, and in a migrate.ts whose migration.sql drops nothing.
function* checkDrop(table: string, schema: 'main' | 'temp'): Work {
  const references = yield {
    sql: `SELECT child.name AS child, json_group_array(fk."from") AS columns
           FROM ${schema}.sqlite_schema AS child, pragma_foreign_key_list(child.name, '${schema}') AS fk
          WHERE (SELECT foreign_keys FROM pragma_foreign_keys)
            AND child.type = 'table' AND child.name <> ?1 COLLATE NOCASE
            AND fk."table" = ?1 COLLATE NOCASE
            AND fk.on_delete IN ('CASCADE', 'SET NULL', 'SET DEFAULT')
            AND EXISTS (SELECT 1 FROM ${schema}.sqlite_schema WHERE type = 'table' AND name = ?1 COLLATE NOCASE)
          GROUP BY child.name, fk.id`,
    params: [table],
    read: true,
  }
  for (const { child, columns } of references) {
    const key: string[] = JSON.parse(String(columns))
    const linked = key.map((column) => `${identifier(column)} IS NOT NULL`).join(' AND ')
    const rows = yield {
      sql: `SELECT 1 FROM ${schema}.${identifier(String(child))} WHERE ${linked} LIMIT 1`,
      read: true,
    }
    if (rows.length)
      throw new Error(
        `dropping ${table} would change rows in ${child}. Drop it in migration.sql and run that with migrate(), which turns foreign keys off and checks them`,
      )
  }
}

type TableChanges = {
  // by name and table: sqlite moves an index along when its table is renamed.
  indexes: Map<string, { sql: string; table: string; columns: string }>
  droppedTemp?: boolean
}

// keeps child rows and sync indexes through a table or column drop, or a table rename.
function* beforeChange(sql: string, changes: TableChanges): Work {
  const dropped = droppedTable(sql)
  if (dropped === null)
    throw new Error(
      'DROP TABLE outside main cannot preserve foreign keys and sync indexes',
    )
  if (dropped) {
    // unqualified drops resolve to a temporary table before its permanent namesake.
    const temporary =
      dropped.schema === 'temp' ||
      (dropped.schema === undefined &&
        (yield {
          sql: "SELECT 1 FROM temp.sqlite_schema WHERE type = 'table' AND name = ?1 COLLATE NOCASE",
          params: [dropped.table],
          read: true,
        }).length > 0)
    yield* checkDrop(dropped.table, temporary ? 'temp' : 'main')
    if (temporary) {
      changes.droppedTemp = true
      return
    }
  }
  const changed = changedColumn(sql)
  const table =
    dropped?.table ?? renamedTable(sql) ?? (changed?.drop ? changed.table : undefined)
  if (table === undefined) return
  const column = changed?.drop ? changed.column : undefined
  const indexes = yield {
    sql: `SELECT indexes.name, indexes.sql,
        (SELECT json_group_array(name) FROM pragma_index_info(indexes.name, 'main')) AS columns
      FROM sqlite_schema AS indexes
      WHERE indexes.type = 'index' AND indexes.tbl_name = ?1 COLLATE NOCASE
        AND indexes.name GLOB '_*_sync_*'${
          column !== undefined
            ? " AND EXISTS (SELECT 1 FROM pragma_index_info(indexes.name, 'main') WHERE name = ?2 COLLATE NOCASE)"
            : ''
        }`,
    params: column !== undefined ? [table, column] : [table],
    read: true,
  }
  for (const index of indexes) {
    if (
      typeof index.name !== 'string' ||
      typeof index.sql !== 'string' ||
      typeof index.columns !== 'string' ||
      !/^_[A-Za-z0-9]+_sync_/.test(index.name)
    )
      continue
    changes.indexes.set(`${index.name} ${table}`, {
      sql: index.sql,
      table,
      columns: index.columns,
    })
    if (column !== undefined) yield { sql: `DROP INDEX main.${identifier(index.name)}` }
  }
}

function migrationDriver(driver: Driver, changes: TableChanges): Driver {
  function checked<T>(sql: string, send: (part: string) => Awaitable<T>, split = false) {
    if (!/\b(?:DROP|RENAME)\b/i.test(sql)) return send(sql)
    let start = 0
    function* prepare(): Work {
      let offset = 0
      for (const statement of statements(sql)) {
        if (
          droppedTable(statement) !== undefined ||
          renamedTable(statement) ||
          changedColumn(statement)?.drop
        ) {
          // an earlier statement can add a reference or rename the table being dropped.
          const prefix = sql.slice(start, offset)
          if (withoutNotes(prefix)) {
            if (!split) throw new Error('run each table change in its own exec')
            yield { sql: prefix }
          }
          start = offset
          yield* beforeChange(statement, changes)
        }
        offset += statement.length + 1
      }
    }
    const ready = execute(driver, prepare())
    return ready ? ready.then(() => send(sql.slice(start))) : send(sql.slice(start))
  }
  return {
    query: (sql, params) => checked(sql, (part) => driver.query(part, params)),
    exec: (sql, params) =>
      checked(sql, (part) => driver.exec(part, params), !params?.length),
  }
}

function* apply(
  migrations: readonly ApplicationMigration[],
  tableName: string,
  seed?: Seed,
  validate?: (driver: Driver) => Awaitable<void>,
  foreignKeys?: 'suspend' | 'preserve',
): Work {
  const ledger = identifier(tableName)
  yield {
    sql: `CREATE TABLE IF NOT EXISTS ${ledger} (name TEXT PRIMARY KEY, "appliedAt" INTEGER NOT NULL)`,
  }
  const applied = new Set(
    (yield { sql: `SELECT name FROM ${ledger}`, read: true }).map((row) => row.name),
  )
  const pending: string[] = []
  const changes: TableChanges = { indexes: new Map() }
  function* change(migration: ApplicationMigration): Work {
    try {
      for (const source of migration.sql.split(breakpoint)) {
        const statement = parseApplicationMigrationStatement(source)
        const {
          sql,
          migrateIfColumnType,
          skipIfTableMissing,
          skipIfColumnExists,
          skipIfColumnMissing,
        } = statement
        const guard = skipIfColumnExists ?? skipIfColumnMissing
        requireBreakpoints(sql, Boolean(guard))
        const body = withoutNotes(sql)
        if (!body || (foreignKeys && foreignKeyPragma.test(body))) continue
        if (
          skipIfTableMissing &&
          !(yield {
            sql: `PRAGMA ${changesMain(sql, skipIfTableMissing) ? 'main.' : ''}table_info(${identifier(skipIfTableMissing)})`,
            read: true,
          }).length
        )
          continue
        const changed = changedColumn(sql)
        if (migrateIfColumnType) {
          const { table, column, declaredType } = migrateIfColumnType
          const actual = yield* guardColumn(table, column, changesMain(sql, table))
          if (!actual || normalType(actual.type) !== normalType(declaredType)) continue
        }
        const condition = guard ?? changed
        if (condition) {
          const hasColumn = yield* (guard ? guardColumn : liveColumn)(
            condition.table,
            condition.column,
            guard ? changesMain(sql, guard.table) : changed?.main,
          )
          if (
            skipIfColumnMissing || (!skipIfColumnExists && changed?.drop)
              ? !hasColumn
              : hasColumn?.name === condition.column
          )
            continue
        }
        yield* beforeChange(sql, changes)
        yield { sql: sqliteMigrationSql(sql), migration: migration.name }
      }
    } catch (error) {
      throw migrationFailure(migration.name, error)
    }
    const { migrate } = migration
    if (migrate)
      yield (driver) =>
        runStatement(migration.name, () => migrate(migrationDriver(driver, changes)))
  }
  for (const migration of migrations) {
    if (applied.has(migration.name)) continue
    if (
      !migration.replaces?.length ||
      !migration.replaces.every((name) => applied.has(name))
    )
      yield* change(migration)
    applied.add(migration.name)
    pending.push(migration.name)
  }
  for (const index of changes.indexes.values()) {
    // a table or column dropped for good takes its index with it.
    const [gone] = yield {
      sql: `SELECT 1 WHERE NOT EXISTS (SELECT 1 FROM pragma_table_info(?1, 'main'))
        OR EXISTS (SELECT 1 FROM json_each(?2) AS indexed WHERE indexed.value IS NOT NULL
          AND NOT EXISTS (SELECT 1 FROM pragma_table_xinfo(?1, 'main') WHERE name = indexed.value COLLATE NOCASE))`,
      params: [index.table, index.columns],
      read: true,
    }
    if (gone) continue
    yield {
      sql: sqliteMigrationSql(index.sql).replace(
        /^(CREATE (?:UNIQUE )?INDEX IF NOT EXISTS )/i,
        '$1main.',
      ),
    }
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
  if (foreignKeys === 'suspend') {
    for (const schema of changes.droppedTemp ? ['main', 'temp'] : ['main']) {
      const [issue] = yield { sql: `PRAGMA ${schema}.foreign_key_check`, read: true }
      if (issue)
        throw new Error(
          `migration violated SQLite foreign keys: ${schema}.${issue.table} row ${issue.rowid} references ${issue.parent}`,
        )
    }
  }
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
      .some(
        (source) =>
          droppedTable(parseApplicationMigrationStatement(source).sql) !== undefined,
      ),
  )
  const work = apply(
    [...migrations].sort((a, b) => a.name.localeCompare(b.name)),
    tableName,
    seed,
    undefined,
    suspendForeignKeys ? 'suspend' : 'preserve',
  )
  await transaction(db, work, suspendForeignKeys)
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
