import type { Column, DataSchema, Table } from './schema'

export const typeName = {
  string: 'TEXT',
  integer: 'INTEGER',
  number: 'REAL',
  boolean: 'INTEGER',
  json: 'TEXT',
  timestamp: 'INTEGER',
} satisfies Record<Column['kind'], string>

export function identifier(name: string): string {
  if (!name || name.includes('\0')) throw new Error('invalid SQLite identifier')
  return `"${name.replaceAll('"', '""')}"`
}

function defaultSql(column: Column): string {
  const value = column.default
  if (value === 'now' && column.kind === 'timestamp') {
    return "(CAST(unixepoch('subsec') * 1000 AS INTEGER))"
  }
  if (value === null) return 'NULL'
  // a json column stores JSON text, so its true is 'true', not a boolean column's 1
  if (typeof value === 'boolean' && column.kind !== 'json') return value ? '1' : '0'
  if (typeof value === 'number') {
    if (!Number.isFinite(value)) throw new Error('SQLite defaults must be finite')
    return String(value)
  }
  const text = column.kind === 'json' ? JSON.stringify(value) : value
  if (typeof text !== 'string' || text.includes('\0'))
    throw new Error('invalid SQLite default')
  return `'${text.replaceAll("'", "''")}'`
}

type TableSnapshot = {
  name: string
  columns: Record<string, { name: string; definition: string; additive: boolean }>
  primaryKey: readonly string[]
  indexes: Record<string, string>
}

export type SchemaSnapshot = {
  version: 1
  tables: Record<string, TableSnapshot>
}

function physicalColumn(table: Table, key: string): string {
  const column = Object.hasOwn(table.columns, key) && table.columns[key]
  if (!column) throw new Error(`unknown column ${table.name}.${key}`)
  return column.name ?? key
}

function buildSnapshot(
  schema: DataSchema,
  includeTable: (table: Table) => boolean,
): SchemaSnapshot {
  return {
    version: 1,
    tables: Object.fromEntries(
      Object.values(schema.tables)
        .filter(includeTable)
        .map((table) => {
          const name = table.dbName ?? table.name
          const columns = Object.fromEntries(
            Object.entries(table.columns).map(([key, column]) => {
              const dbColumn = column.name ?? key
              const required = !column.optional || table.primaryKey.includes(key)
              const defaultValue =
                column.default === undefined ? undefined : defaultSql(column)
              const parts = [typeName[column.kind]]
              if (defaultValue !== undefined) parts.push(`DEFAULT ${defaultValue}`)
              if (required) parts.push('NOT NULL')
              if (column.unique) parts.push('UNIQUE')
              if (column.references) {
                const target = schema.tables[column.references.table]
                if (!target) throw new Error(`unknown table ${column.references.table}`)
                const targetName = target.dbName ?? target.name
                const targetColumn = physicalColumn(target, column.references.column)
                parts.push(
                  `REFERENCES ${identifier(targetName)} (${identifier(targetColumn)})`,
                )
                if (column.references.onDelete)
                  parts.push(`ON DELETE ${column.references.onDelete.toUpperCase()}`)
              }
              return [
                key,
                {
                  name: dbColumn,
                  definition: parts.join(' '),
                  additive:
                    !column.unique &&
                    !defaultValue?.startsWith('(') &&
                    (!required ||
                      (defaultValue !== undefined && defaultValue !== 'NULL')) &&
                    (!column.references ||
                      defaultValue === undefined ||
                      defaultValue === 'NULL'),
                },
              ]
            }),
          )
          const indexes = Object.fromEntries(
            Object.entries(table.indexes).map(([index, options]) => [
              index,
              `CREATE ${options.unique ? 'UNIQUE ' : ''}INDEX IF NOT EXISTS ${identifier(index)} ON ${identifier(name)} (${options.columns.map((key) => identifier(physicalColumn(table, key))).join(', ')})${options.where ? ` WHERE ${options.where}` : ''}`,
            ]),
          )
          return [
            table.name,
            {
              name,
              columns,
              primaryKey: table.primaryKey.map((key) => physicalColumn(table, key)),
              indexes,
            },
          ]
        }),
    ),
  }
}

export function snapshot(schema: DataSchema): SchemaSnapshot {
  return buildSnapshot(schema, (table) => !table.local)
}

export function localSnapshot(schema: DataSchema): SchemaSnapshot {
  return buildSnapshot(schema, (table) => table.local === 'device')
}

export function createTable(table: TableSnapshot, name = table.name, ifNotExists = true) {
  const definitions = Object.values(table.columns).map(
    (column) => `${identifier(column.name)} ${column.definition}`,
  )
  definitions.push(`PRIMARY KEY (${table.primaryKey.map(identifier).join(', ')})`)
  return `CREATE TABLE ${ifNotExists ? 'IF NOT EXISTS ' : ''}${identifier(name)} (\n  ${definitions.join(',\n  ')}\n)`
}

function matching<T extends { name: string }>(
  before: Record<string, T>,
  after: Record<string, T>,
) {
  const used = new Set<string>()
  const matches = new Map<string, T>()
  for (const [key, next] of Object.entries(after)) {
    const renamedKey = Object.entries(before).find(
      ([oldKey, old]) => old.name === next.name && !used.has(oldKey),
    )
    if (!renamedKey) continue
    const [oldKey, oldValue] = renamedKey
    used.add(oldKey)
    matches.set(key, oldValue)
  }
  for (const key of Object.keys(after)) {
    if (matches.has(key) || used.has(key) || !Object.hasOwn(before, key)) continue
    used.add(key)
    matches.set(key, before[key])
  }
  return {
    matches,
    removed: Object.entries(before)
      .filter(([key]) => !used.has(key))
      .map(([, value]) => value),
  }
}

export function diffSchema(before: SchemaSnapshot, after: SchemaSnapshot): string[] {
  const { matches, removed } = matching(before.tables, after.tables)
  const statements: string[] = []
  for (const table of removed) statements.push(`DROP TABLE ${identifier(table.name)}`)
  for (const [key, next] of Object.entries(after.tables)) {
    const previous = matches.get(key)
    if (!previous) {
      statements.push(createTable(next), ...Object.values(next.indexes))
      continue
    }

    const columns = matching(previous.columns, next.columns)
    const oldNames = new Map(
      Object.entries(next.columns).flatMap(([columnKey, column]) => {
        const old = columns.matches.get(columnKey)
        return old ? [[old.name, column.name] as const] : []
      }),
    )
    const rebuild =
      columns.removed.length > 0 ||
      previous.primaryKey.length !== next.primaryKey.length ||
      previous.primaryKey.some(
        (column, index) => oldNames.get(column) !== next.primaryKey[index],
      ) ||
      Object.entries(next.columns).some(([columnKey, column]) => {
        const old = columns.matches.get(columnKey)
        return old ? old.definition !== column.definition : !column.additive
      })

    if (rebuild) {
      const temp = `__new_${next.name}`
      const copy = Object.entries(next.columns).flatMap(([columnKey, column]) => {
        const previousColumn = columns.matches.get(columnKey)
        return previousColumn
          ? [[identifier(column.name), identifier(previousColumn.name)] as const]
          : []
      })
      if (copy.length === 0)
        throw new Error(`cannot preserve rows while rebuilding ${previous.name}`)
      if (previous.name !== next.name) {
        statements.push(
          `ALTER TABLE ${identifier(previous.name)} RENAME TO ${identifier(next.name)}`,
        )
      }
      statements.push(
        createTable(next, temp, false),
        `INSERT INTO ${identifier(temp)} (${copy.map(([name]) => name).join(', ')}) SELECT ${copy.map(([, name]) => name).join(', ')} FROM ${identifier(next.name)}`,
        `DROP TABLE ${identifier(next.name)}`,
        `ALTER TABLE ${identifier(temp)} RENAME TO ${identifier(next.name)}`,
        ...Object.values(next.indexes),
      )
      continue
    }

    if (previous.name !== next.name) {
      statements.push(
        `ALTER TABLE ${identifier(previous.name)} RENAME TO ${identifier(next.name)}`,
      )
    }
    for (const [columnKey, column] of Object.entries(next.columns)) {
      const old = columns.matches.get(columnKey)
      const prefix = `ALTER TABLE ${identifier(next.name)}`
      if (!old)
        statements.push(
          `${prefix} ADD COLUMN ${identifier(column.name)} ${column.definition}`,
        )
      else if (old.name !== column.name)
        statements.push(
          `${prefix} RENAME COLUMN ${identifier(old.name)} TO ${identifier(column.name)}`,
        )
    }
    for (const [index, sql] of Object.entries(previous.indexes)) {
      if (sql !== next.indexes[index])
        statements.push(`DROP INDEX IF EXISTS ${identifier(index)}`)
    }
    for (const [index, sql] of Object.entries(next.indexes)) {
      if (sql !== previous.indexes[index]) statements.push(sql)
    }
  }
  return statements
}
