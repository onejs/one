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

// ordinary leading notes are not sql or guards. expose the first directive
// or statement so column checks see the same command sqlite executes.
function withoutNotes(source: string) {
  return source
    .trim()
    .replace(/^(?:--(?! migrate-if-)[^\n]*(?:\n|$)[ \t\n]*)+/, '')
    .trim()
}

export function parseApplicationMigrationStatement(
  source: string,
): ApplicationMigrationStatement {
  let sql = withoutNotes(source)
  const tableMatch = sql.match(TABLE_DIRECTIVE)
  const skipIfTableMissing = tableMatch?.[1]
  if (tableMatch) {
    sql = withoutNotes(sql.slice(tableMatch[0].length))
  }

  const typeMatch = sql.match(COLUMN_TYPE_DIRECTIVE)
  if (typeMatch) {
    return {
      sql: sql.slice(typeMatch[0].length).trim(),
      ...(skipIfTableMissing ? { skipIfTableMissing } : null),
      migrateIfColumnType: {
        table: typeMatch[1],
        column: typeMatch[2],
        declaredType: typeMatch[3],
      },
    }
  }

  const columnMatch = sql.match(COLUMN_DIRECTIVE)
  if (!columnMatch) {
    // a directive that fails to parse degrades into an ordinary sql comment and
    // the statement it was written to guard then runs on every namespace. these
    // guards front a DROP TABLE on a live table, so a typo, a `timestamp(3)`,
    // or a CRLF line ending must fail the migration rather than silently
    // widening it.
    if (sql.startsWith('-- migrate-if-')) {
      throw new Error(
        `unparsable application migration directive: ${sql.split('\n')[0].trim()}`,
      )
    }
    return {
      sql,
      ...(skipIfTableMissing ? { skipIfTableMissing } : null),
    }
  }
  const condition = { table: columnMatch[2], column: columnMatch[3] }
  return {
    sql: sql.slice(columnMatch[0].length).trim(),
    ...(skipIfTableMissing ? { skipIfTableMissing } : null),
    ...(columnMatch[1] === 'exists'
      ? { skipIfColumnMissing: condition }
      : { skipIfColumnExists: condition }),
  }
}

const identifierPattern = '("(?:[^"]|"")+"|`[^`]+`|\\[[^\\]]+\\]|[A-Za-z_][A-Za-z0-9_]*)'
const alterColumn = new RegExp(
  `^ALTER\\s+TABLE\\s+${identifierPattern}\\s+(ADD|DROP)\\s+(?:COLUMN\\s+)?${identifierPattern}(?=\\s|;|$)`,
  'i',
)
const dropTable = new RegExp(
  `^DROP\\s+TABLE\\s+(?:IF\\s+EXISTS\\s+)?${identifierPattern}(?=\\s|;|$)`,
  'i',
)

function unquote(name: string) {
  return name.startsWith('"')
    ? name.slice(1, -1).replaceAll('""', '"')
    : /^[`[]/.test(name)
      ? name.slice(1, -1)
      : name
}

export function changedColumn(sql: string) {
  const match = alterColumn.exec(sql)
  return match
    ? {
        table: unquote(match[1]),
        column: unquote(match[3]),
        drop: match[2].toUpperCase() === 'DROP',
      }
    : undefined
}

export function droppedTable(sql: string) {
  const match = dropTable.exec(sql)
  return match ? unquote(match[1]) : undefined
}

export function sqliteMigrationSql(sql: string) {
  return sql.replace(
    /^CREATE\s+(TABLE|(?:UNIQUE\s+)?INDEX)(?!\s+IF\s+NOT\s+EXISTS\b)\s+/i,
    'CREATE $1 IF NOT EXISTS ',
  )
}
