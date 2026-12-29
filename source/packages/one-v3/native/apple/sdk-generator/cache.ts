import { createHash, randomUUID } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { isBunEmbedded } from '@one/bundler/bun-process'

const revisions = new Map<boolean, string>()
export const sdkGeneratorRevision = () => revisionOf(true)
// link parts are cut from finished tables, so an edit to them keeps every table
export const sdkTableRevision = () => revisionOf(false)

function revisionOf(linkParts: boolean): string {
  const known = revisions.get(linkParts)
  if (known) return known
  const hash = createHash('sha256')
  if (existsSync(join(import.meta.dirname, 'emit.ts'))) {
    for (const name of readdirSync(import.meta.dirname)
      .filter((name) => name.endsWith('.ts') && (linkParts || name !== 'link-parts.ts'))
      .sort()) {
      hash
        .update(name)
        .update('\0')
        .update(readFileSync(join(import.meta.dirname, name)))
        .update('\0')
    }
  } else {
    const entry = isBunEmbedded(Bun.main) ? process.execPath : Bun.main
    hash.update(readFileSync(entry))
  }
  const revision = hash.digest('hex')
  revisions.set(linkParts, revision)
  return revision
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

// what the compiler said about exact inputs, so a generator edit compiles only the
// frameworks whose swift it changed. a failure without an answer is not kept
export async function rememberSdkCheck(
  inputs: unknown,
  check: () => Promise<string[]>,
): Promise<string[]> {
  const dir = join(homedir(), '.cache', 'one', 'sdk-checks')
  const key = createHash('sha256').update(JSON.stringify(inputs)).digest('hex')
  const file = join(dir, key + '.json')
  const saved = readSdkCacheRecord(file)
  if (
    Array.isArray(saved) &&
    saved.every((item): item is string => typeof item === 'string')
  )
    return saved
  const result = await check()
  mkdirSync(dir, { recursive: true })
  writeSdkCacheRecord(file, result)
  return result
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
