import { createHash, randomUUID } from 'node:crypto'
import {
  existsSync,
  readFileSync,
  readdirSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { join } from 'node:path'
import { isBunEmbedded } from '@one/bundler/bun-process'

let revision: string | undefined
export function sdkGeneratorRevision(): string {
  if (revision) return revision
  const hash = createHash('sha256')
  if (existsSync(join(import.meta.dirname, 'emit.ts'))) {
    for (const name of readdirSync(import.meta.dirname)
      .filter((name) => name.endsWith('.ts'))
      .sort()) {
      hash
        .update(name)
        .update('\0')
        .update(readFileSync(join(import.meta.dirname, name)))
        .update('\0')
    }
  } else {
    hash.update(readFileSync(generatorBinary(Bun.main, process.execPath)))
  }
  revision = hash.digest('hex')
  return revision
}

// a compiled executable embeds the generator, so its own bytes stand for its source
export function generatorBinary(main: string, execPath: string) {
  return isBunEmbedded(main) ? execPath : main
}

export function readSdkCacheRecord(file: string): unknown {
  try {
    return JSON.parse(readFileSync(file, 'utf8'))
  } catch (error) {
    if (
      error instanceof SyntaxError ||
      (error instanceof Error && 'code' in error && error.code === 'ENOENT')
    )
      return null
    throw error
  }
}

export function writeSdkCacheRecord(file: string, value: unknown): void {
  const partial = `${file}.${process.pid}.${randomUUID()}.tmp`
  try {
    writeFileSync(partial, JSON.stringify(value))
    renameSync(partial, file)
  } finally {
    rmSync(partial, { force: true })
  }
}
