import { createNativeService } from '../serviceDriver.native'
import type {
  DatabaseBindings,
  DatabaseExecuteMode,
  DatabaseResult,
  DatabaseValue,
  OneDatabase,
} from '../specs/OneDatabase.nitro'
import type {
  SQLiteArguments as Arguments,
  SQLiteBindings as Bindings,
  SQLiteDatabase,
  SQLiteRow as Row,
  SQLiteStatement,
  SQLiteValue as Value,
} from './databaseContract'

function bindValue(value: Value): DatabaseValue {
  if (!(value instanceof Uint8Array)) return value
  const { buffer, byteLength, byteOffset } = value
  return buffer instanceof ArrayBuffer &&
    byteOffset === 0 &&
    byteLength === buffer.byteLength
    ? buffer
    : Uint8Array.from(value).buffer
}

function isPositional(value: Value | Bindings | undefined): value is readonly Value[] {
  return Array.isArray(value)
}

function parameters(args: Arguments): DatabaseBindings {
  const first = args[0]
  if (args.length === 1) {
    if (isPositional(first)) return Array.from(first, bindValue)
    if (first !== null && typeof first === 'object' && !(first instanceof Uint8Array))
      return Object.fromEntries(
        Object.entries(first).map(([name, value]) => [name, bindValue(value)]),
      )
  }
  return args.map((value) => {
    if (value !== null && typeof value === 'object' && !(value instanceof Uint8Array))
      throw new TypeError('invalid SQLite binding')
    return bindValue(value)
  })
}

function decode(value: DatabaseValue): Value {
  return value instanceof ArrayBuffer ? new Uint8Array(value) : value
}

function namedRow(columns: string[], row: DatabaseValue[]): Row {
  return Object.fromEntries(columns.map((name, i) => [name, decode(row[i])]))
}

function mutationResult({ changes, lastInsertRowid }: DatabaseResult) {
  return { changes, lastInsertRowid }
}

export class Database implements SQLiteDatabase {
  private readonly native: OneDatabase
  private transactionDepth = 0
  private readonly queries = new Map<string, ReturnType<Database['prepare']>>()

  constructor(path = ':memory:') {
    this.native = createNativeService<OneDatabase>('OneDatabase')
    this.native.open(path)
  }

  static openAsync(path = ':memory:'): Promise<AsyncDatabase> {
    return AsyncDatabase.open(path)
  }

  exec(sql: string): void {
    this.native.exec(sql)
  }

  close(): void {
    this.native.close()
    this.queries.clear()
  }

  prepare(sql: string): SQLiteStatement {
    const statement = this.native.prepare(sql)
    const execute = (mode: DatabaseExecuteMode, args: Arguments) =>
      this.native.execute(statement, parameters(args), mode)
    const prepared = {
      all: (...args: Arguments): Row[] => {
        const { columns, rows } = execute('all', args)
        return rows.map((row) => namedRow(columns, row))
      },
      get: (...args: Arguments): Row | null => {
        const { columns, rows } = execute('get', args)
        return rows.length ? namedRow(columns, rows[0]) : null
      },
      values: (...args: Arguments): Value[][] =>
        execute('all', args).rows.map((row) => row.map(decode)),
      run: (...args: Arguments) => mutationResult(execute('run', args)),
      finalize: () => {
        this.native.finalize(statement)
        if (this.queries.get(sql) === prepared) this.queries.delete(sql)
      },
    }
    return prepared
  }

  query(sql: string) {
    let statement = this.queries.get(sql)
    if (!statement) {
      statement = this.prepare(sql)
      this.queries.set(sql, statement)
    }
    return statement
  }

  transaction<T extends unknown[], R>(fn: (...args: T) => R): (...args: T) => R {
    return (...args) => {
      const name = `one_transaction_${this.transactionDepth}`
      this.exec(`SAVEPOINT ${name}`)
      this.transactionDepth++
      try {
        const result = fn(...args)
        this.exec(`RELEASE ${name}`)
        return result
      } catch (error) {
        this.exec(`ROLLBACK TO ${name}; RELEASE ${name}`)
        throw error
      } finally {
        this.transactionDepth--
      }
    }
  }
}

class AsyncDatabase {
  private constructor(private readonly native: OneDatabase) {}

  static async open(path: string): Promise<AsyncDatabase> {
    const native = createNativeService<OneDatabase>('OneDatabase')
    await native.openAsync(path)
    return new AsyncDatabase(native)
  }

  exec(sql: string): Promise<void> {
    return this.native.execAsync(sql)
  }

  close(): Promise<void> {
    return this.native.closeAsync()
  }

  async prepare(sql: string) {
    const native = this.native
    const statement = await native.prepareAsync(sql)
    const execute = (mode: DatabaseExecuteMode, args: Arguments) =>
      native.executeAsync(statement, parameters(args), mode)

    async function* chunks(args: Arguments) {
      let result = await execute('all', args)
      const columns = result.columns
      try {
        for (;;) {
          yield { columns, rows: result.rows }
          if (result.cursor === undefined) return
          result = await native.fetchAsync(result.cursor)
        }
      } finally {
        if (result.cursor !== undefined) await native.cancelAsync(result.cursor)
      }
    }

    async function* iterateValues(...args: Arguments) {
      for await (const { rows } of chunks(args)) {
        for (const row of rows) yield row.map(decode)
      }
    }

    return {
      all: async (...args: Arguments): Promise<Row[]> => {
        const result: Row[] = []
        for await (const { columns, rows } of chunks(args)) {
          for (const row of rows) result.push(namedRow(columns, row))
        }
        return result
      },
      get: async (...args: Arguments): Promise<Row | null> => {
        const { columns, rows } = await execute('get', args)
        return rows.length ? namedRow(columns, rows[0]) : null
      },
      values: async (...args: Arguments): Promise<Value[][]> => {
        const result: Value[][] = []
        for await (const { rows } of chunks(args)) {
          for (const row of rows) result.push(row.map(decode))
        }
        return result
      },
      iterateValues,
      run: async (...args: Arguments) => mutationResult(await execute('run', args)),
      runBatch: (batch: readonly Bindings[]) =>
        native.executeBatchAsync(
          statement,
          batch.map((bindings) => parameters([bindings])),
        ),
      finalize: () => native.finalizeAsync(statement),
    }
  }
}
