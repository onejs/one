import { readFileSync } from 'node:fs'
import { createResourcePathResolver } from './resourcePath'
import type { CompilerPlugin } from './types'

const prefix = 'one-raw:'

export function rawResource(root: string, publicDir?: string): CompilerPlugin {
  const resolvePath = createResourcePathResolver(root, publicDir)
  return {
    name: 'one:raw-resource',
    resolve(specifier, importer) {
      const separator = specifier.indexOf('?')
      if (
        separator < 0 ||
        !new URLSearchParams(specifier.slice(separator + 1)).has('raw')
      )
        return
      const path = resolvePath(specifier.slice(0, separator), importer)
      if (path) return { kind: 'virtual', id: prefix + path.file }
    },
    load: {
      filter: /^one-raw:/,
      run(id) {
        const file = id.slice(prefix.length)
        return {
          contents: `export default ${JSON.stringify(readFileSync(file, 'utf8'))}`,
          loader: 'js',
          watchFiles: [file],
        }
      },
    },
  }
}
