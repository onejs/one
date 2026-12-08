import { dirname, isAbsolute, relative, resolve, sep } from 'node:path'
import { environmentAliases } from './environmentAliases'
import { frameworkModule } from './frameworkFiles'
import {
  CLIENT_PREFIX,
  LOADER_JSX_MODULE,
  LOADER_JSX_PREFIX,
  UNIVERSAL_ID,
  collectLoaderJSXRegistrationImports,
  transformUseClient,
} from './loaderJSXTransform'
import { parseSync } from './oxc'
import { resolvePath } from './resolvePath'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps } from './sourceMap'
import type { OneProjectOptions } from './projectOptions'
import type { CompilerPlugin } from './types'

const LINK_MODULE = frameworkModule('packages/one-v3/src/router/Link')

export function loaderClient(
  root: string,
  routerRoot = 'app',
  aliases?: OneProjectOptions['alias'],
  // the web build's platform plugin, so a loader reaching a `.web` module registers it
  platformFiles?: CompilerPlugin,
): CompilerPlugin {
  const routeDir = resolve(root, routerRoot)
  const alias = environmentAliases(root, aliases)
  return {
    name: 'one:loader-client',
    namespaces: ['virtual'],
    resolve(specifier) {
      if (specifier.startsWith(LOADER_JSX_PREFIX))
        return { kind: 'virtual', id: specifier }
    },
    load: {
      filter: /^virtual:one-loader-jsx-/,
      run(id, environment) {
        if (id.startsWith(CLIENT_PREFIX)) {
          const file = id.slice(CLIENT_PREFIX.length)
          const path = relative(root, file).split(sep).join('/')
          const lazy = environment.consumer === 'client' && environment.platform === 'web'
          return {
            loader: 'js',
            contents: lazy
              ? `import { registerLoaderClientModule } from ${JSON.stringify(LOADER_JSX_MODULE)};\nregisterLoaderClientModule(${JSON.stringify(path)}, () => import(${JSON.stringify(file)}));`
              : `import { registerLoaderClientModule } from ${JSON.stringify(LOADER_JSX_MODULE)};\nimport * as mod from ${JSON.stringify(file)};\nregisterLoaderClientModule(${JSON.stringify(path)}, mod);`,
          }
        }
        if (id === UNIVERSAL_ID) {
          return {
            loader: 'js',
            contents: `import { registerLoaderClient } from ${JSON.stringify(LOADER_JSX_MODULE)};
import { Link } from ${JSON.stringify(LINK_MODULE)};
registerLoaderClient('one#Link', Link);`,
          }
        }
      },
    },
    transform: {
      filter: /\.[jt]sx?$/,
      run(module, id, environment) {
        if (
          typeof module.contents !== 'string' ||
          /(?:^|[\\/])node_modules(?:[\\/]|$)/.test(id)
        )
          return
        const result = transformUseClient(module.contents, id, root)
        if (!result) {
          const offset = relative(routeDir, id)
          if (
            offset === '..' ||
            offset.startsWith(`..${sep}`) ||
            isAbsolute(offset) ||
            !/\bloader\b|renderJSX|ServerJSX|renderMarkdown/.test(module.contents)
          )
            return
          const source = module.contents
          const parsed = parseSync(id, source)
          if (parsed.errors.length) return
          const watchFiles = new Set(module.watchFiles ?? [])
          return collectLoaderJSXRegistrationImports(
            parsed.program,
            id,
            async (specifier: string, importer: string) => {
              try {
                const resolved =
                  platformFiles?.resolve?.(specifier, importer, environment, 'import') ??
                  alias.resolve?.(specifier, importer, environment, 'import')
                if (resolved?.kind === 'virtual') return
                const path = resolved?.path ?? resolvePath(specifier, dirname(importer))
                if (isAbsolute(path)) watchFiles.add(path)
                return { id: path, external: resolved?.external }
              } catch {
                return
              }
            },
          ).then((imports: string[]) => {
            const universal = `import '${UNIVERSAL_ID}'`
            if (/ServerJSX/.test(source) && !imports.includes(universal))
              imports.unshift(universal)
            if (!imports.length) return { ...module, watchFiles: [...watchFiles] }
            const edited = new SourceEdits(source)
            edited.append(`\n${imports.join('\n')}\n`)
            const map = edited.generateMap({ hires: true }).toString()
            return {
              ...module,
              contents: edited.toString(),
              watchFiles: [...watchFiles],
              map: composeSourceMaps(map, module.map),
            }
          })
        }
        const map = result.map.toString()
        return {
          ...module,
          contents: result.code,
          map: composeSourceMaps(map, module.map),
        }
      },
    },
  }
}
