const COLUMN_DIRECTIVE =
  /^-- migrate-if-column-(exists|missing) ([A-Za-z_][A-Za-z0-9_]*)\.([A-Za-z_][A-Za-z0-9_]*)\n/
// an affinity repair rebuilds its table, so it must run only where the column
// still carries the drifted declaration. the guard reads the live pragma type
// rather than the migration ledger: a namespace reaches the wrong affinity from
// the era its table was created in, and that is invisible in the ledger.
// the field name and semantics are limesync's `migrateIfColumnType`, so the
// cloudflare runner honors the same guard this applier does.
const COLUMN_TYPE_DIRECTIVE =
  /^-- migrate-if-column-type ([A-Za-z_][A-Za-z0-9_]*)\.([A-Za-z_][A-Za-z0-9_]*) ([A-Za-z][A-Za-z0-9 ]*)\n/
const TABLE_DIRECTIVE = /^-- migrate-if-table-exists ([A-Za-z_][A-Za-z0-9_]*)\n/

export type ApplicationMigrationStatement = {
  sql: string
  migrateIfColumnType?: { column: string; declaredType: string; table: string }
  skipIfColumnExists?: { column: string; table: string }
  skipIfColumnMissing?: { column: string; table: string }
  skipIfTableMissing?: string
}

// a pasted space or stray punctuation must not turn a guard into a note.
const directive = /^--[^\w\n]*migrate-if-/i
// quoted values can contain comment delimiters, and sqlite accepts comments
// wherever it accepts whitespace, including between a keyword and a name.
const sqlTokens =
  /--[^\n]*|\/\*[\s\S]*?(?:\*\/|$)|'(?:[^']|'')*'|"(?:""|[^"])*"|`(?:``|[^`])*`|\[[^\]]*\]|(?!\ufeff)[\w$\u0080-\uffff]+|[^\s]/g

// leave even a malformed guard visible so it cannot silently become a comment.
export function withoutNotes(source: string) {
  let sql = source.trim()
  while (sql.startsWith('/*') || (sql.startsWith('--') && !directive.test(sql))) {
    const stop = sql.startsWith('/*') ? '*/' : '\n'
    const end = sql.indexOf(stop, 2)
    if (end < 0) return ''
    sql = sql.slice(end + stop.length).trimStart()
  }
  return sql
}

export function parseApplicationMigrationStatement(
  source: string,
): ApplicationMigrationStatement {
  const statement: ApplicationMigrationStatement = { sql: withoutNotes(source) }
  const tableMatch = statement.sql.match(TABLE_DIRECTIVE)
  if (tableMatch) {
    statement.skipIfTableMissing = tableMatch[1]
    statement.sql = withoutNotes(statement.sql.slice(tableMatch[0].length))
  }

  const type = statement.sql.match(COLUMN_TYPE_DIRECTIVE)
  const column = statement.sql.match(COLUMN_DIRECTIVE)
  if (type) {
    statement.migrateIfColumnType = {
      table: type[1],
      column: type[2],
      declaredType: type[3],
    }
  } else if (column) {
    const condition = { table: column[2], column: column[3] }
    if (column[1] === 'exists') statement.skipIfColumnMissing = condition
    else statement.skipIfColumnExists = condition
  }

  // notes after the last column guard are part of the deployed sql hash.
  const guard = type ?? column
  if (guard) statement.sql = statement.sql.slice(guard[0].length).trim()
  if (statement.sql.includes('--')) {
    for (const [token] of statement.sql.matchAll(sqlTokens)) {
      if (directive.test(token))
        throw new Error(`unparsable application migration directive: ${token.trim()}`)
    }
  }
  return statement
}

function unquote(name: string) {
  if (name.startsWith('[')) return name.slice(1, -1)
  const quote = name[0]
  return quote === '"' || quote === '`' || quote === "'"
    ? name.slice(1, -1).replaceAll(quote + quote, quote)
    : name
}

function* syntax(sql: string): Generator<string, undefined> {
  for (const [token] of sql.matchAll(sqlTokens)) {
    if (!token.startsWith('--') && !token.startsWith('/*')) yield token
  }
}

export function* statements(sql: string) {
  let start = 0
  for (const { 0: token, index } of sql.matchAll(sqlTokens)) {
    if (token !== ';') continue
    yield sql.slice(start, index)
    start = index + 1
  }
  yield sql.slice(start)
}

function tableStatement(sql: string, expected?: 'ALTER' | 'DROP') {
  const tokens = syntax(sql)
  const next = () => tokens.next().value
  let verb = next()?.toUpperCase()
  while (verb === ';') verb = next()?.toUpperCase()
  if (expected && verb !== expected) return
  // skip CTE bodies, which can read a different schema from the write.
  if (verb === 'WITH') {
    let depth = 0
    let previous: string | undefined
    for (let token = next(); token; token = next()) {
      if (token === '(') depth++
      else if (token === ')') depth--
      // the write follows the last body. a name may itself be REPLACE.
      else if (
        !depth &&
        previous === ')' &&
        /^(?:SELECT|INSERT|REPLACE|UPDATE|DELETE)$/i.test(token)
      ) {
        verb = token.toUpperCase()
        break
      }
      previous = token
    }
  }
  let name = next()
  if (verb === 'ALTER' || verb === 'DROP') {
    if (name?.toUpperCase() !== 'TABLE') return
    name = next()
    if (verb === 'DROP' && name?.toUpperCase() === 'IF') {
      if (next()?.toUpperCase() !== 'EXISTS') return
      name = next()
    }
  } else if (verb && /^(UPDATE|INSERT|DELETE|REPLACE)$/.test(verb)) {
    if (name?.toUpperCase() === 'OR') {
      next()
      name = next()
    }
    if (verb !== 'UPDATE') {
      if (name?.toUpperCase() !== (verb === 'DELETE' ? 'FROM' : 'INTO')) return
      name = next()
    }
  } else {
    return
  }
  let operation = next()
  const schema = operation === '.' && name ? unquote(name).toLowerCase() : undefined
  if (schema !== undefined) {
    if (schema === 'temp' && verb !== 'DROP') return
    if (schema !== 'main' && schema !== 'temp') return null
    name = next()
    operation = next()
  }
  if (name)
    return { table: unquote(name), schema, operation: operation?.toUpperCase(), next }
}

export function changedColumn(sql: string) {
  const change = tableStatement(sql, 'ALTER')
  if (change?.operation !== 'ADD' && change?.operation !== 'DROP') return
  let column = change.next()
  if (column?.toUpperCase() === 'COLUMN') column = change.next()
  if (column)
    return {
      table: change.table,
      // an unqualified name reaches a temp table first, as sqlite resolves it
      main: change.schema === 'main',
      column: unquote(column),
      drop: change.operation === 'DROP',
    }
}

export function droppedTable(sql: string) {
  return tableStatement(sql, 'DROP')
}

export function renamedTable(sql: string) {
  const change = tableStatement(sql, 'ALTER')
  if (change?.operation === 'RENAME' && change.next()?.toUpperCase() === 'TO')
    return change.table
}

// qualify only a guard on the write target. a source table resolves independently.
export function changesMain(sql: string, table: string) {
  const target = tableStatement(sql)
  return target?.schema === 'main' && target.table.toLowerCase() === table.toLowerCase()
}

// the runner skips, reserves indexes and checks foreign keys per statement. a
// column change it skips would take whatever follows with it, unless a guard asked for that.
export function requireBreakpoints(sql: string, guarded: boolean) {
  if (!sql.includes(';') || !/\b(?:ALTER|DROP)\b/i.test(sql)) return
  let follows = false
  let column = false
  for (const statement of statements(sql)) {
    const [verb, object] = syntax(statement)
    if (!verb) continue
    if (column) throw new Error('use --> statement-breakpoint after a column change')
    if (follows && /^(?:DROP|ALTER)$/i.test(verb) && object?.toUpperCase() === 'TABLE')
      throw new Error('use --> statement-breakpoint before ALTER TABLE or DROP TABLE')
    follows = true
    column = !guarded && changedColumn(statement) !== undefined
  }
}

export function sqliteMigrationSql(sql: string) {
  return withoutNotes(sql).replace(
    /^CREATE\s+(TABLE|(?:UNIQUE\s+)?INDEX)(?!\s+IF\s+NOT\s+EXISTS\b)\s+/i,
    'CREATE $1 IF NOT EXISTS ',
  )
}
