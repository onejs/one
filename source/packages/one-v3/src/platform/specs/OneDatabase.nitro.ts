import type { HybridObject, Int64 } from 'react-native-nitro-modules'

export type DatabaseValue = string | number | Int64 | ArrayBuffer | null
export type DatabaseBindings = DatabaseValue[] | Record<string, DatabaseValue>
export type DatabaseExecuteMode = 'all' | 'get' | 'run'

export interface DatabaseResult {
  columns: string[]
  rows: DatabaseValue[][]
  changes: number
  lastInsertRowid: number
  cursor?: number
}

export interface OneDatabase extends HybridObject<{ ios: 'c++' }> {
  open(path: string): void
  exec(sql: string): void
  prepare(sql: string): number
  execute(
    statement: number,
    parameters: DatabaseBindings,
    mode: DatabaseExecuteMode,
  ): DatabaseResult
  finalize(statement: number): void
  close(): void

  openAsync(path: string): Promise<void>
  execAsync(sql: string): Promise<void>
  prepareAsync(sql: string): Promise<number>
  executeAsync(
    statement: number,
    parameters: DatabaseBindings,
    mode: DatabaseExecuteMode,
  ): Promise<DatabaseResult>
  executeBatchAsync(statement: number, batch: DatabaseBindings[]): Promise<void>
  fetchAsync(cursor: number): Promise<DatabaseResult>
  cancelAsync(cursor: number): Promise<void>
  finalizeAsync(statement: number): Promise<void>
  closeAsync(): Promise<void>
}
