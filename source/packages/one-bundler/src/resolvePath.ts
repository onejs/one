import { readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { fileURLToPath } from 'node:url'
import { dirname, join, moduleId, resolve } from '@one/host-paths/path'

function record(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

export function resolvePath(specifier: string, from = process.cwd()): string {
  if (process.platform === 'win32' && from.startsWith('/')) {
    try {
      from = fileURLToPath('file://' + from)
    } catch {
      from = from.slice(1)
    }
  }
  const directory = resolve(from)
  const require = createRequire(join(directory, 'package.json'))
  const path = moduleId(require.resolve(specifier))
  if (
    specifier.startsWith('./') ||
    specifier.startsWith('../') ||
    specifier.startsWith('node:')
  )
    return path

  try {
    const manifest = require.resolve(specifier + '/package.json')
    const data: unknown = JSON.parse(readFileSync(manifest, 'utf8'))
    if (!record(data)) return path
    const main = record(data.exports) ? data.exports['.'] : undefined
    const entry = record(main) ? main.import : undefined
    const imported = record(entry) ? entry.default : entry
    if (typeof imported === 'string') return join(dirname(manifest), imported)
    if (typeof data.module === 'string') return join(dirname(manifest), data.module)
  } catch {
    return path
  }
  return path
}
