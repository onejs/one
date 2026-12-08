import { Database } from 'bun:sqlite'
import { existsSync } from 'node:fs'
import { mkdir, readdir, readFile, rename, rm, writeFile } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { oneCommandUsage } from '../cli/cliArguments'
import { converge, migrate } from './migration'
import { identifier, diffSchema, snapshot } from './sql'
import type { DataSchema } from './schema'
import type { SchemaSnapshot } from './sql'

type Options = {
  schema?: string
  migrations?: string
}

type Migration = Parameters<typeof migrate>[1]['migrations'][number]

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value)
}

function isSnapshot(value: unknown): value is SchemaSnapshot {
  if (!isRecord(value) || value.version !== 1 || !isRecord(value.tables)) return false
  return Object.values(value.tables).every(
    (table) =>
      isRecord(table) &&
      typeof table.name === 'string' &&
      Array.isArray(table.primaryKey) &&
      table.primaryKey.every((key) => typeof key === 'string') &&
      isRecord(table.indexes) &&
      Object.values(table.indexes).every((sql) => typeof sql === 'string') &&
      isRecord(table.columns) &&
      Object.values(table.columns).every(
        (column) =>
          isRecord(column) &&
          typeof column.name === 'string' &&
          typeof column.definition === 'string' &&
          typeof column.additive === 'boolean',
      ),
  )
}

async function migrationNames(directory: string) {
  if (!existsSync(directory)) return []
  return (await readdir(directory, { withFileTypes: true }))
    .filter((entry) => entry.isDirectory())
    .map((entry) => entry.name)
    .sort()
}

async function readMigrations(
  directory: string,
  names: readonly string[],
): Promise<Migration[]> {
  return Promise.all(
    names.map(async (name) => {
      const sql = await readFile(join(directory, name, 'migration.sql'), 'utf8')
      const code = join(directory, name, 'migrate.ts')
      if (!existsSync(code)) return { name, sql }
      return {
        name,
        sql,
        async migrate(driver) {
          const module: { default?: Migration['migrate'] } = await import(
            pathToFileURL(code).href
          )
          if (typeof module.default !== 'function')
            throw new Error(`${code} must default export a migration function`)
          await module.default(driver)
        },
      }
    }),
  )
}

async function readSchema(path: string) {
  const module: { schema?: DataSchema } = await import(pathToFileURL(path).href)
  if (!module.schema?.tables || !module.schema.relationships) {
    throw new Error(`${path} must export a schema from createSchema`)
  }
  return module.schema
}

async function writeSnapshot(path: string, content: string) {
  const temp = path + '.' + crypto.randomUUID()
  try {
    await writeFile(temp, content)
    await rename(temp, path)
  } finally {
    await rm(temp, { force: true })
  }
}

async function makeMigration(
  directory: string,
  name: string,
  sql: string,
  typescript: boolean,
) {
  if (!/^[a-z0-9]+(?:[_-][a-z0-9]+)*$/i.test(name)) {
    throw new Error('migration names use letters, digits, underscores and hyphens')
  }
  const timestamp = new Date().toISOString().replace(/\D/g, '')
  const path = join(directory, `${timestamp}_${name}`)
  await mkdir(directory, { recursive: true })
  await mkdir(path)
  try {
    await writeFile(join(path, 'migration.sql'), sql)
    if (typescript) {
      await writeFile(
        join(path, 'migrate.ts'),
        "import type { migrate } from 'one/data'\n\nconst up: NonNullable<Parameters<typeof migrate>[1]['migrations'][number]['migrate']> = (db) => {\n}\n\nexport default up\n",
      )
    }
  } catch (error) {
    await rm(path, { recursive: true, force: true })
    throw error
  }
  return path
}

export async function runData(
  root: string,
  args: readonly string[],
  flags: { seed?: boolean; ts?: boolean },
  config: Options = {},
) {
  const [command, name, ...extra] = args
  if (
    extra.length ||
    !['generate', 'custom', 'migrate', 'push', 'status'].includes(command) ||
    (command === 'custom' && !name) ||
    (name && command !== 'generate' && command !== 'custom') ||
    (flags.seed && command !== 'migrate') ||
    (flags.ts && command !== 'custom')
  ) {
    throw new Error(oneCommandUsage('data'))
  }
  const schemaPath = resolve(root, config.schema ?? 'data/schema.ts')
  const directory = resolve(root, config.migrations ?? 'data/migrations')

  if (command === 'custom') {
    console.log(await makeMigration(directory, name, '', flags.ts ?? false))
    return
  }
  if (command === 'generate') {
    const next = snapshot(await readSchema(schemaPath))
    const snapshotPath = join(directory, '_snapshot.json')
    const content = JSON.stringify(next, null, 2) + '\n'
    const previousContent = existsSync(snapshotPath)
      ? await readFile(snapshotPath, 'utf8')
      : undefined
    let before: SchemaSnapshot = { version: 1, tables: {} }
    if (previousContent !== undefined) {
      const previous: unknown = JSON.parse(previousContent)
      if (!isSnapshot(previous))
        throw new Error(`invalid SQLite snapshot ${snapshotPath}`)
      before = previous
    }
    const statements = diffSchema(before, next)
    if (statements.length === 0) {
      if (
        previousContent !== undefined &&
        JSON.stringify(before) !== JSON.stringify(next)
      ) {
        await writeSnapshot(snapshotPath, content)
      }
      console.log('Schema is up to date')
      return
    }
    const path = await makeMigration(
      directory,
      name ?? 'schema',
      statements.join(';\n--> statement-breakpoint\n') + ';\n',
      false,
    )
    try {
      await writeSnapshot(snapshotPath, content)
    } catch (error) {
      await rm(path, { recursive: true, force: true })
      throw error
    }
    console.log(path)
    return
  }

  const databasePath = join(dirname(schemaPath), 'database.sqlite')
  const tableName = '_app_migrations'
  const names = await migrationNames(directory)
  if (command === 'status' && !existsSync(databasePath)) {
    for (const pending of names) console.log(`pending ${pending}`)
    return
  }
  await mkdir(dirname(databasePath), { recursive: true })
  using db = new Database(databasePath, { create: true })
  db.exec('PRAGMA foreign_keys = ON; PRAGMA busy_timeout = 5000')
  if (command === 'push') {
    await converge(db, await readSchema(schemaPath))
    return
  }
  if (command === 'status') {
    const ledger = db
      .query('SELECT name FROM sqlite_schema WHERE type = ? AND name = ?')
      .get('table', tableName)
    const applied = new Set(
      ledger
        ? db
            .query(`SELECT name FROM ${identifier(tableName)}`)
            .all()
            .map((row) => isRecord(row) && row.name)
        : [],
    )
    for (const migration of names)
      console.log(`${applied.has(migration) ? 'applied' : 'pending'} ${migration}`)
    return
  }
  const seedPath = join(dirname(schemaPath), 'seed.ts')
  const seed =
    flags.seed && existsSync(seedPath)
      ? (await import(pathToFileURL(seedPath).href)).default
      : undefined
  if (flags.seed && seed === undefined)
    throw new Error(`${seedPath} must default export seed rows or a function`)
  await migrate(db, { migrations: await readMigrations(directory, names), seed })
}
