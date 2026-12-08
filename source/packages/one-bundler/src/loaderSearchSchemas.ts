import { isAbsolute, join, relative, resolve, sep } from 'node:path'
import { createSearchSchemaScanner } from './searchParamSchemas'
import type { CompilerPlugin } from './types'
import type { RouteManifest } from '@one/route-manifest'

export function loaderSearchSchemas(
  root: string,
  routerRoot: string,
  routeManifest: () => RouteManifest,
): CompilerPlugin {
  const appDir = resolve(root, routerRoot)
  return {
    name: 'one:loader-search-schemas',
    transform: {
      filter: /\.[cm]?[jt]sx?$/,
      run(module, id, environment) {
        if (
          environment.consumer !== 'server' ||
          typeof module.contents !== 'string' ||
          !/\bloader\b/.test(module.contents)
        )
          return
        const offset = relative(appDir, id)
        if (offset === '..' || offset.startsWith(`..${sep}`) || isAbsolute(offset)) return
        const contextKey = `./${offset.split(sep).join('/')}`
        const manifest = routeManifest()
        const files = new Set<string>()
        for (const route of manifest.pages) {
          const chain = [...route.layouts.map(({ file }) => file), route.file]
          const at = chain.indexOf(contextKey)
          if (at !== -1) {
            for (const layout of chain.slice(0, at + 1)) files.add(layout)
          }
        }
        if (!files.size) return
        const scanner = createSearchSchemaScanner(root)
        if (!scanner.exportsLoader(id)) return
        const result = scanner.scan([...files].map((key) => join(appDir, key)))
        let imports = ''
        const reads: string[] = []
        for (const ref of result.schemas) {
          if (ref.module === id && ref.local) reads.push(`() => ${ref.local}`)
          else {
            const namespace = `__oneSearchModule${reads.length}`
            imports += `import * as ${namespace} from ${JSON.stringify(ref.module)};\n`
            reads.push(`() => ${namespace}[${JSON.stringify(ref.name)}]`)
          }
        }
        return {
          ...module,
          contents: reads.length
            ? `${module.contents}\n${imports}export const __oneSearchSchemas = [${reads.join(', ')}];\n`
            : module.contents,
          watchFiles: [
            ...new Set<string>([...(module.watchFiles ?? []), ...result.files]),
          ],
        }
      },
    },
  }
}
