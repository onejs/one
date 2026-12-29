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

function tableStatement(sql: string, verb: 'ALTER' | 'DROP') {
  const tokens = syntax(sql)
  const next = () => tokens.next().value
  let first = next()
  while (first === ';') first = next()
  if (first?.toUpperCase() !== verb || next()?.toUpperCase() !== 'TABLE') return

  let name = next()
  if (verb === 'DROP' && name?.toUpperCase() === 'IF') {
    if (next()?.toUpperCase() !== 'EXISTS') return
    name = next()
  }
  let operation = next()
  const main = operation === '.'
  if (main && name) {
    const schema = unquote(name).toLowerCase()
    // a temp table has no sync index and no child rows to keep
    if (schema === 'temp') return
    if (schema !== 'main') return null
    name = next()
    operation = next()
  }
  if (name)
    return { table: unquote(name), main, operation: operation?.toUpperCase(), next }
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
      main: change.main,
      column: unquote(column),
      drop: change.operation === 'DROP',
    }
}

export function droppedTable(sql: string) {
  const change = tableStatement(sql, 'DROP')
  return change && change.table
}

export function renamedTable(sql: string) {
  const change = tableStatement(sql, 'ALTER')
  if (change?.operation === 'RENAME' && change.next()?.toUpperCase() === 'TO')
    return change.table
}

// whether a table change names main, so its guard must not read a temp table
export function changesMain(sql: string) {
  return Boolean((tableStatement(sql, 'ALTER') ?? tableStatement(sql, 'DROP'))?.main)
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
