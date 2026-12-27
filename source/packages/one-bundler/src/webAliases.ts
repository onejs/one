import { readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import onePackage from '../../one-v3/package.json'
import { frameworkFile, frameworkModule } from './frameworkFiles'
import { dirname, modulePath, resolve } from './hostPaths'
import { LOADER_JSX_PREFIX } from './loaderJSXTransform'
import { exportsFrom, oneUI, specializeOne, specializeSubpathImports } from './oneUI'
import { parseSync } from './oxc'
import type { CompilerPlugin } from './types'

export const oneJsxRuntimeSpecifiers: readonly string[] = [
  'one/jsx-runtime',
  'one/jsx-dev-runtime',
]

const routerSpecifier = 'virtual:one-web-router'
const webSubpaths = new Map<string, string>()
for (const [name, entry] of Object.entries(onePackage.exports)) {
  if (
    name !== './android' &&
    name !== './code' &&
    name !== './crypto' &&
    name !== './database' &&
    name !== './dom' &&
    name !== './dom/client' &&
    name !== './game' &&
    name !== './gestures' &&
    name !== './ios' &&
    name !== './values' &&
    name !== './keyboard' &&
    name !== './macos' &&
    name !== './skin' &&
    name !== './stage' &&
    name !== './ui' &&
    name !== './widgets'
  )
    continue
  if (typeof entry === 'string') webSubpaths.set(`one${name.slice(1)}`, entry)
  else if ('default' in entry) webSubpaths.set(`one${name.slice(1)}`, entry.default)
}
// export targets name source files; the published bundler sits beside
// their compiled .js, so resolve the target without its extension
const subpathFile = (specifier: string) => {
  const part = webSubpaths.get(specifier)
  return part && frameworkModule('packages/one-v3/' + part.replace(/\.tsx?$/, ''))
}
// every graph shares the framework's react so app and third-party hooks see one instance.
// its entries resolve before any build runs: once a build has read the app's node_modules,
// bun answers a lookup from the framework's directory with the app's own copy
const frameworkRequire = createRequire(frameworkFile('packages/one-bundler/src/'))
const frameworkReact = new Map<string, string>()
for (const name of ['react', 'react-dom', 'scheduler']) {
  // the starter's type paths can resolve react/package.json to the declarations
  const runtime = frameworkRequire.resolve(name)
  const manifest: { exports?: Record<string, unknown> } = JSON.parse(
    readFileSync(resolve(dirname(runtime), 'package.json'), 'utf8'),
  )
  for (const entry of Object.keys(manifest.exports ?? { '.': '' }))
    if (entry !== './package.json')
      frameworkReact.set(
        name + entry.slice(1),
        modulePath(frameworkRequire.resolve(name + entry.slice(1))),
      )
}
const routerModule = frameworkModule('packages/one-v3/src/router/web')
const routerIndex = frameworkModule('packages/one-v3/src/router/index')
const webPlatform = frameworkModule('packages/one-v3/src/platform/namespace.web')

export function webAliases(
  renderer = routerModule,
  specializeImport?: (specifier: string) => boolean,
): CompilerPlugin {
  const react = frameworkModule('packages/one-v3/src/platform/web/react')
  const jsxRuntime = frameworkModule('packages/one-v3/src/platform/web/jsx-runtime')
  const jsxDevRuntime = frameworkModule(
    'packages/one-v3/src/platform/web/jsx-dev-runtime',
  )
  const directImports =
    specializeImport && renderer === routerModule ? new Map<string, string>() : undefined
  if (directImports) {
    for (const file of [routerModule, routerIndex]) {
      const { module } = parseSync(file, readFileSync(file, 'utf8'))
      for (const { entries } of module.staticExports) {
        for (const { exportName, importName, moduleRequest } of entries) {
          if (!exportName.name) continue
          const target = moduleRequest?.value
          directImports.set(
            exportName.name,
            target?.startsWith('.') && importName.name === exportName.name
              ? resolve(dirname(file), target)
              : routerSpecifier,
          )
        }
      }
    }
    // names the router and the platform reach through `export *`
    for (const [name, part] of exportsFrom(routerModule, 'web'))
      if (!directImports.has(name) && part.named === name)
        directImports.set(name, part.source)
    for (const [name, part] of exportsFrom(webPlatform, 'web')) {
      if (part.source === webPlatform || part.named !== name) continue
      if (directImports.has(name)) directImports.delete(name)
      else directImports.set(name, part.source)
    }
  }
  const directExports = directImports
    ? new Map([...directImports].map(([name, source]) => [name, { source, named: name }]))
    : undefined
  const requestContext = frameworkModule('packages/one-bundler/src/requestContext')
  const requestContextBase = requestContext.replace(/\.[^.]+$/, '')
  const ui = oneUI({ kind: 'virtual', id: 'one/app' }, specializeImport?.('one') ?? false)
  return {
    name: 'one:web-aliases',
    resolve(specifier, importer, environment, kind) {
      if (environment.consumer === 'client') {
        // specializing a packed re-export turns its relative path into an absolute one.
        const target = specifier.startsWith('.')
          ? resolve(dirname(importer), specifier)
          : specifier
        if (
          target === '@one/bundler/request-context' ||
          target === requestContext ||
          target === requestContextBase
        )
          return {
            kind: 'file',
            path: frameworkModule('packages/one-bundler/src/clientRequestContext'),
          }
      }
      if (
        specifier === routerSpecifier ||
        (specifier === 'one' && importer.startsWith(LOADER_JSX_PREFIX))
      )
        return { kind: 'file', path: renderer }
      if (specifier === 'one/router') return { kind: 'file', path: routerIndex }
      const platform = ui.resolve?.(specifier, importer, environment, kind)
      if (platform) return platform
      if (specifier === 'one/routes')
        return {
          kind: 'file',
          path: frameworkModule('packages/one-v3/src/routes'),
        }
      if (specifier === 'one/markdown')
        return {
          kind: 'file',
          path: frameworkModule(
            environment.consumer === 'client'
              ? 'packages/one-v3/src/markdown/index.browser'
              : 'packages/one-v3/src/markdown/index',
          ),
        }
      if (specifier === 'one/data')
        return {
          kind: 'file',
          path: frameworkModule('packages/one-v3/src/data/index'),
        }
      const part = subpathFile(specifier)
      if (part) return { kind: 'file', path: part }
      if (specifier === 'one/style')
        return {
          kind: 'file',
          path: frameworkModule('packages/one-v3/src/style/index'),
        }
      if (oneJsxRuntimeSpecifiers.includes(specifier))
        return {
          kind: 'file',
          path: frameworkModule('packages/one-v3/src/' + specifier.slice('one/'.length)),
        }
      // react's own cjs runtimes reassign their local require binding
      if (
        specifier === 'react' &&
        importer !== react &&
        !importer.includes('/node_modules/react/')
      )
        return { kind: 'file', path: react }
      if (specifier === 'react/jsx-runtime' && importer !== jsxRuntime)
        return { kind: 'file', path: jsxRuntime }
      if (specifier === 'react/jsx-dev-runtime' && importer !== jsxDevRuntime)
        return { kind: 'file', path: jsxDevRuntime }
      if (/^(?:react|react-dom|scheduler)(?:\/|$)/.test(specifier))
        return {
          kind: 'file',
          path:
            frameworkReact.get(specifier) ??
            modulePath(frameworkRequire.resolve(specifier)),
        }
    },
    load: {
      filter: /^one\/app$/,
      run(_id, _environment, kind) {
        if (kind !== 'virtual') return
        return {
          loader: 'js',
          contents: `export {createElement} from 'react';
export * from ${JSON.stringify(renderer)};
export * from ${JSON.stringify(webPlatform)};
export * from 'one/routes';`,
        }
      },
    },
    syntax: specializeImport
      ? {
          filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
          run(source, id, environment, kind, getSyntax, getEdits) {
            if (kind !== 'file') return
            if (/['"]one\/[^'"]+['"]/.test(source))
              specializeSubpathImports(
                getSyntax(),
                getEdits,
                (specifier) =>
                  specializeImport(specifier) ? subpathFile(specifier) : undefined,
                environment.platform,
              )
            if (!directImports || !/['"]one['"]/.test(source))
              return ui.syntax?.run(source, id, environment, kind, getSyntax, getEdits)
            const syntax = getSyntax()
            const movedSources = new Set<number>()
            for (const { entries, moduleRequest } of syntax.parsed.module.staticImports) {
              const specifier = moduleRequest.value
              if (!entries.length || specifier !== 'one' || !specializeImport(specifier))
                continue
              const names = entries.filter(({ isType }) => !isType)
              const targets = new Set(
                names.map(({ importName }) =>
                  importName.kind === 'Name'
                    ? directImports.get(importName.name ?? '')
                    : undefined,
                ),
              )
              if (targets.size !== 1) continue
              const target = targets.values().next().value
              if (!target) continue
              movedSources.add(moduleRequest.start)
              getEdits().overwrite(
                moduleRequest.start,
                moduleRequest.end,
                JSON.stringify(target),
              )
            }
            if (ui.syntax && /\bfrom\s*['"]one['"]/.test(source))
              specializeOne(
                syntax,
                getEdits(),
                directExports,
                movedSources,
                specializeImport('one') ? 'web' : undefined,
                // the namespace's own One, whose member reads resolve to their modules
                { source: webPlatform, named: 'One' },
              )
          },
        }
      : undefined,
  }
}
