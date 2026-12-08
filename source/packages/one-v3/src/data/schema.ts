export type ColumnKind =
  | 'string'
  | 'integer'
  | 'number'
  | 'boolean'
  | 'json'
  | 'timestamp'
type Value =
  | string
  | number
  | boolean
  | null
  | readonly Value[]
  | { readonly [key: string]: Value }
type DeleteAction = 'cascade' | 'set null' | 'restrict'

export type Column = {
  kind: ColumnKind
  name?: string
  optional: boolean
  default?: Value
  unique?: true
  references?: { table: string; column: string; onDelete?: DeleteAction }
}

export class ColumnBuilder<
  T extends Value,
  Kind extends ColumnKind,
  Optional extends boolean = false,
> {
  constructor(readonly column: Column & { kind: Kind; optional: Optional; value?: T }) {}

  optional() {
    return new ColumnBuilder<T, Kind, true>({ ...this.column, optional: true })
  }

  from(name: string) {
    return new ColumnBuilder<T, Kind, Optional>({ ...this.column, name })
  }

  default(value: T | 'now') {
    return new ColumnBuilder<T, Kind, Optional>({ ...this.column, default: value })
  }

  unique() {
    return new ColumnBuilder<T, Kind, Optional>({ ...this.column, unique: true })
  }

  references<
    const D extends TableInput,
    K extends keyof D['definition']['columns'] & string,
  >(
    table: D,
    column: K,
    options?: { onDelete?: DeleteAction },
  ): ColumnBuilder<T, Kind, Optional>
  references(
    table: string,
    column: string,
    options?: { onDelete?: DeleteAction },
  ): ColumnBuilder<T, Kind, Optional>
  references(
    table: string | TableInput,
    column: string,
    options?: { onDelete?: DeleteAction },
  ) {
    return new ColumnBuilder<T, Kind, Optional>({
      ...this.column,
      references: {
        table: typeof table === 'string' ? table : table.definition.name,
        column,
        ...options,
      },
    })
  }
}

export function string<T extends string = string>() {
  return new ColumnBuilder<T, 'string'>({ kind: 'string', optional: false })
}

export function integer() {
  return new ColumnBuilder<number, 'integer'>({ kind: 'integer', optional: false })
}

export function number() {
  return new ColumnBuilder<number, 'number'>({ kind: 'number', optional: false })
}

export function boolean() {
  return new ColumnBuilder<boolean, 'boolean'>({ kind: 'boolean', optional: false })
}

export function json<T extends Value = Value>() {
  return new ColumnBuilder<T, 'json'>({ kind: 'json', optional: false })
}

export function timestamp() {
  return new ColumnBuilder<number, 'timestamp'>({ kind: 'timestamp', optional: false })
}

type Columns = Record<string, Column>
type Builders = Record<string, { readonly column: Column }>
type ColumnName<C extends Columns> = keyof C & string
type ResolvedColumns<B extends Builders> = { [K in keyof B]: B[K]['column'] }

function resolveColumns<const B extends Builders>(builders: B): ResolvedColumns<B>
function resolveColumns(builders: Builders): Columns {
  return Object.fromEntries(
    Object.entries(builders).map(([name, builder]) => [name, builder.column]),
  )
}

export type LocalPersistence = 'device' | 'memory'
export type LocalOptions<Persistence extends LocalPersistence = LocalPersistence> = {
  persistence?: Persistence
}

export type Table<
  Name extends string = string,
  C extends Columns = Columns,
  Public extends boolean = boolean,
  Local extends LocalPersistence | false = LocalPersistence | false,
> = {
  name: Name
  dbName?: string
  columns: C
  primaryKey: readonly string[]
  public: Public
  readonly local: Local extends LocalPersistence ? Local : undefined
  indexes: Readonly<
    Record<string, { columns: readonly string[]; unique?: boolean; where?: string }>
  >
}

export class TableBuilder<
  Name extends string,
  C extends Columns,
  Public extends boolean = boolean,
  Local extends LocalPersistence | false = false,
> {
  constructor(readonly definition: Table<Name, C, Public, Local>) {}

  public() {
    return new TableBuilder<Name, C, true, false>({
      ...this.definition,
      public: true,
      local: undefined,
    })
  }

  private() {
    return new TableBuilder<Name, C, false, false>({
      ...this.definition,
      public: false,
      local: undefined,
    })
  }

  local(options?: { persistence?: 'device' }): TableBuilder<Name, C, false, 'device'>
  local(options: { persistence: 'memory' }): TableBuilder<Name, C, false, 'memory'>
  local<const Persistence extends LocalPersistence = 'device'>(
    options?: LocalOptions<Persistence>,
  ): TableBuilder<Name, C, false, Persistence>
  local(options?: LocalOptions): TableBuilder<Name, C, false, LocalPersistence> {
    const persistence: LocalPersistence = options?.persistence ?? 'device'
    return new TableBuilder<Name, C, false, LocalPersistence>({
      ...this.definition,
      public: false,
      local: persistence,
    })
  }

  from(dbName: string) {
    return new TableBuilder<Name, C, Public, Local>({ ...this.definition, dbName })
  }

  columns<const B extends Builders>(builders: B) {
    return new TableBuilder<Name, ResolvedColumns<B>, Public, Local>({
      ...this.definition,
      columns: resolveColumns(builders),
      primaryKey: [],
      indexes: {},
    })
  }

  primaryKey(...columns: [ColumnName<C>, ...ColumnName<C>[]]) {
    return new TableBuilder<Name, C, Public, Local>({
      ...this.definition,
      primaryKey: columns,
    })
  }

  index(
    name: string,
    columns: readonly [ColumnName<C>, ...ColumnName<C>[]],
    options?: { unique?: boolean; where?: string },
  ) {
    if (Object.hasOwn(this.definition.indexes, name)) {
      throw new Error(`duplicate index ${name}`)
    }
    return new TableBuilder<Name, C, Public, Local>({
      ...this.definition,
      indexes: { ...this.definition.indexes, [name]: { columns, ...options } },
    })
  }
}

export function table<const Name extends string>(name: Name) {
  return new TableBuilder<Name, Record<never, never>, false, false>({
    name,
    columns: {},
    primaryKey: [],
    indexes: {},
    public: false,
    local: undefined,
  })
}

type TableInput = { readonly definition: Table }
type Cardinality = 'one' | 'many'
type Connection<
  PathTable extends string = string,
  Kind extends Cardinality = Cardinality,
> = {
  sourceField: readonly string[]
  destField: readonly string[]
  destSchema: PathTable
  cardinality: Kind
}

type Link<
  From extends Columns,
  Dest extends Table<Name, Columns>,
  Name extends string,
> = {
  sourceField: readonly [ColumnName<From>, ...ColumnName<From>[]]
  destField: readonly [ColumnName<Dest['columns']>, ...ColumnName<Dest['columns']>[]]
  destSchema: { readonly definition: Dest }
}

type Connect<C extends Columns, Kind extends Cardinality> = <const D extends TableInput>(
  configuration: Link<C, D['definition'], D['definition']['name']> & { destSchema: D },
) => readonly [Connection<D['definition']['name'], Kind>]

type Relationship<Name extends string = string> = {
  name: Name
  relationships: Readonly<Record<string, readonly Connection[]>>
}

export function relationships<
  const T extends TableInput,
  const R extends Readonly<Record<string, readonly Connection[]>>,
>(
  source: T,
  configure: (builders: {
    one: Connect<T['definition']['columns'], 'one'>
    many: Connect<T['definition']['columns'], 'many'>
  }) => R,
): { name: T['definition']['name']; relationships: R } {
  const connect =
    <Kind extends Cardinality>(
      cardinality: Kind,
    ): Connect<T['definition']['columns'], Kind> =>
    ({ sourceField, destField, destSchema }) => [
      { sourceField, destField, destSchema: destSchema.definition.name, cardinality },
    ]
  return {
    name: source.definition.name,
    relationships: configure({ one: connect('one'), many: connect('many') }),
  }
}

export type DataSchema = {
  tables: Readonly<Record<string, Table>>
  relationships: Readonly<Record<string, Relationship['relationships']>>
}

export function createSchema<
  const T extends readonly TableInput[],
  const R extends readonly Relationship[] = readonly [],
>(options: {
  tables: T
  relationships?: R
}): {
  tables: { readonly [Entry in T[number]['definition'] as Entry['name']]: Entry }
  relationships: {
    readonly [Entry in R[number] as Entry['name']]: Entry['relationships']
  }
}
export function createSchema(options: {
  tables: readonly TableInput[]
  relationships?: readonly Relationship[]
}): DataSchema {
  const tables = Object.fromEntries(
    options.tables.map(({ definition }) => [definition.name, definition]),
  )
  const usedTableNames = new Set<string>()
  const usedIndexNames = new Set<string>()
  if (Object.keys(tables).length !== options.tables.length)
    throw new Error('duplicate table name')

  for (const definition of Object.values(tables)) {
    const name = definition.dbName ?? definition.name
    if (!name || usedTableNames.has(name.toLowerCase()))
      throw new Error(`invalid or duplicate SQLite table ${name}`)
    usedTableNames.add(name.toLowerCase())
    if (!definition.primaryKey.length) throw new Error(`${name} requires a primary key`)
    const usedColumns = new Set<string>()
    for (const [key, column] of Object.entries(definition.columns)) {
      const dbName = (column.name ?? key).toLowerCase()
      if (!dbName || usedColumns.has(dbName))
        throw new Error(`invalid or duplicate SQLite column ${name}.${key}`)
      usedColumns.add(dbName)
      if (column.references) {
        const target = tables[column.references.table]
        const ref = column.references.column
        if (!target || !Object.hasOwn(target.columns, ref)) {
          throw new Error(`unknown foreign key ${column.references.table}.${ref}`)
        }
        if (Boolean(definition.local) !== Boolean(target.local)) {
          throw new Error(
            `invalid foreign key ${definition.name}.${key} -> ${target.name}.${ref}: local and server tables cannot reference each other`,
          )
        }
        if (definition.local === 'device' && target.local === 'memory') {
          throw new Error(
            `invalid foreign key ${definition.name}.${key} -> ${target.name}.${ref}: device tables cannot have a foreign key referencing a memory-only table`,
          )
        }
      }
    }
    for (const index of Object.keys(definition.indexes)) {
      if (!index || usedIndexNames.has(index.toLowerCase()))
        throw new Error(`invalid or duplicate SQLite index ${index}`)
      usedIndexNames.add(index.toLowerCase())
    }
  }

  const relationMap = Object.fromEntries(
    (options.relationships ?? []).map((definition) => [
      definition.name,
      definition.relationships,
    ]),
  )
  if (Object.keys(relationMap).length !== (options.relationships?.length ?? 0)) {
    throw new Error('duplicate relationships for a table')
  }
  for (const [name, relations] of Object.entries(relationMap)) {
    const from = tables[name]
    if (!from) throw new Error(`unknown relationship source ${name}`)
    for (const path of Object.values(relations)) {
      let source = from
      for (const connection of path) {
        const dest = tables[connection.destSchema]
        if (
          !dest ||
          (source.public && !dest.public) ||
          Boolean(source.local) !== Boolean(dest.local) ||
          connection.sourceField.length !== connection.destField.length ||
          connection.sourceField.some((key) => !Object.hasOwn(source.columns, key)) ||
          connection.destField.some((key) => !Object.hasOwn(dest.columns, key))
        ) {
          throw new Error(
            `invalid relationship ${source.name} -> ${connection.destSchema}`,
          )
        }
        source = dest
      }
    }
  }

  return { tables, relationships: relationMap }
}
