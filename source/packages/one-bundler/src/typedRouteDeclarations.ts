import { dirname, relative, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { routeDeclarations } from '@one/route-manifest/declarations'
import { createSearchSchemaScanner, type SearchSchemaScan } from './searchParamSchemas'
import type { RouteManifest } from '@one/route-manifest'

export function typedRouteDeclarations(
  root: string,
  output: string,
  manifest: Pick<RouteManifest, 'pages' | 'layouts'>,
  changed: readonly string[],
  scans: Map<string, SearchSchemaScan>,
) {
  const directory = dirname(output)
  const scanner = createSearchSchemaScanner(root)
  const files = new Set<string>()
  const unassociated = new Set<string>()
  const text = routeDeclarations(manifest, (file, layouts) => {
    const entries = [file, ...layouts].filter((path) => /\.[jt]sx?$/.test(path))
    const key = JSON.stringify(entries)
    const cached = scans.get(key)
    const scan =
      cached && !changed.some((path) => cached.files.has(path))
        ? cached
        : scanner.scan(entries.map((path) => resolve(directory, path)))
    scans.set(key, scan)
    for (const file of scan.files) files.add(file)
    for (const { file, line } of scan.unassociated)
      unassociated.add(`${relative(root, file)}:${line}`)
    return scan.schemas.map((schema) => {
      let module = schema.module
      if (schema.isFile) {
        module = posixSeparators(relative(directory, module)).replace(
          /\.(?:tsx?|jsx?|mjs)$/,
          '',
        )
        if (!module.startsWith('.')) module = './' + module
      }
      return `typeof import(${JSON.stringify(module)})[${JSON.stringify(schema.name)}]`
    })
  })
  return { text, files, scans, unassociated }
}
