import { createHash, randomUUID } from 'node:crypto'
import { mkdir, readFile, rename, rm, writeFile } from 'node:fs/promises'
import { join } from 'node:path'
import { owningWorkspaceRoot } from './workspaceRoot'

type TransformResult = { contents: string; map?: string }

async function readIfPresent(file: string) {
  try {
    return await readFile(file, 'utf8')
  } catch (error) {
    if (error instanceof Error && 'code' in error && error.code === 'ENOENT') return
    throw error
  }
}

export function transformCache(
  root: string,
  name: string,
  compiler: (URL | string)[],
  cacheRoot = join(root, 'node_modules', '.cache', 'one'),
) {
  const directory = join(cacheRoot, name)
  let setup: Promise<string | undefined> | undefined
  async function setupCache() {
    const lock =
      (await readIfPresent(join(root, 'bun.lock'))) ??
      (await readIfPresent(join(owningWorkspaceRoot(root), 'bun.lock')))
    if (!lock) return
    await mkdir(directory, { recursive: true })
    const hash = createHash('sha256').update(lock)
    for (const file of compiler) hash.update(await readFile(file))
    return hash.digest('hex')
  }

  return async function compile(
    filename: string,
    source: TransformResult,
    options: string,
    transform: () => TransformResult | undefined,
  ) {
    const compilerKey = await (setup ??= setupCache())
    if (!compilerKey) return transform()
    const key = createHash('sha256')
      .update(
        JSON.stringify([
          compilerKey,
          options,
          transform.toString(),
          filename,
          source.contents,
          source.map,
        ]),
      )
      .digest('hex')
    const file = join(directory, key)
    const cached = await readIfPresent(file)
    if (cached !== undefined) {
      const line = cached.indexOf('\n')
      if (line !== -1)
        return {
          contents: cached.slice(line + 1),
          map: cached.slice(0, line) || undefined,
        }
    }

    const result = transform()
    if (result) {
      const pending = file + '.' + randomUUID()
      try {
        await writeFile(pending, (result.map ?? '') + '\n' + result.contents)
        await rename(pending, file)
      } catch (error) {
        await rm(pending, { force: true })
        throw error
      }
    }
    return result
  }
}
