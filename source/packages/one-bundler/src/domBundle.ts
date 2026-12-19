import { createHash } from 'node:crypto'
import { realpathSync } from 'node:fs'
import { basename, dirname, join, relative, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { posixSeparators } from '@one/host-paths'
import { build, resolveSync } from 'bun'
import { createBunPlugin } from './bun'
import { environmentAliases } from './environmentAliases'
import { environmentGuard } from './environmentGuard'
import { importMetaGlob } from './importMetaGlob'
import { postcssPlugin } from './postcss'
import { loadProjectRoutes, type OneProjectOptions } from './projectOptions'
import { rawResource } from './rawResource'
import { userBunPlugins } from './userBunPlugins'
import { webAliases } from './webAliases'
import { resolveWebRenderer } from './webEntry'
import { webEnvironment } from './webEnvironment'
import { webPlatform } from './webPlatform'
import type { CompilerPlugin } from './types'
import type { ProjectRoutes } from '@one/route-manifest/project'

type ReadDOMDirective = (
  contents: string,
  file: string,
  options: { root: string; routerRoot: string; ignoredRouteFiles?: readonly string[] },
) => boolean

const entryPrefix = 'virtual:one-dom-entry/'
const sourceFiles = /\.[cm]?[jt]sx?$/

export function createDOMBundle(
  root: string,
  oneOptions: OneProjectOptions,
  mode: 'development' | 'production',
  dependencyRoot = root,
  projectRoutes?: ProjectRoutes,
) {
  root = realpathSync(root)
  const entries = new Map<string, string>()
  const devPages = new Map<string, Promise<Map<string, Blob>>>()
  let directive: Promise<ReadDOMDirective> | undefined
  let discovery: Promise<ProjectRoutes> | undefined
  const native: CompilerPlugin = {
    name: 'one:dom-proxy',
    transform: {
      filter: sourceFiles,
      async run(module, file, _environment, kind) {
        const contents = module.contents
        if (
          kind !== 'file' ||
          typeof contents !== 'string' ||
          !contents.includes('use dom')
        )
          return
        directive ??= import(
          pathToFileURL(
            join(
              dirname(resolveSync('one/package.json', dependencyRoot)),
              'dist/esm/vite/dom/directive.mjs',
            ),
          ).href
        ).then(({ readDOMDirective }) => {
          if (typeof readDOMDirective !== 'function')
            throw new Error(
              'the installed One package does not provide the DOM directive parser',
            )
          return readDOMDirective
        })
        const read = await directive
        const routes =
          projectRoutes ?? (await (discovery ??= loadProjectRoutes(root, oneOptions)))
        const { paths } = routes.scan({
          platform: 'ios',
          ignored: oneOptions.router?.ignoredRouteFiles,
        })
        const isRoute = paths.some((path) => resolve(routes.directory, path) === file)
        if (
          !read(contents, file, {
            root,
            routerRoot: routes.routerRoot,
            ignoredRouteFiles: isRoute ? [] : ['**/*'],
          })
        )
          return
        const path = realpathSync(file)
        const identity = posixSeparators(relative(root, path))
        const id =
          'dom-' + createHash('sha256').update(identity).digest('hex').slice(0, 32)
        entries.set(id, path)
        return {
          loader: 'js',
          contents: `import {createDOMComponent} from 'one/dom/native';export default createDOMComponent(${JSON.stringify(id)})`,
        }
      },
    },
  }
  const browser: CompilerPlugin = {
    name: 'one:dom-entry',
    resolve(specifier) {
      if (specifier.startsWith(entryPrefix)) {
        const id = specifier.slice(entryPrefix.length)
        if (entries.has(id)) return { kind: 'virtual', id }
      }
      if (specifier === 'one/dom/client')
        return { kind: 'file', path: resolveSync(specifier, dependencyRoot) }
    },
    load: {
      filter: /^dom-[a-f0-9]{32}$/,
      run(id, _environment, kind) {
        const path = entries.get(id)
        if (kind !== 'virtual' || !path) return
        return {
          loader: 'js',
          contents: `import Component from ${JSON.stringify(path)};import {mountDOMComponent} from 'one/dom/client';mountDOMComponent(Component,${JSON.stringify(id)})`,
        }
      },
    },
  }
  const browserContext = async () => {
    const environment = webEnvironment({
      root,
      oneOptions,
      target: 'client',
      mode,
    })
    const host = createBunPlugin(
      [
        browser,
        ...(await userBunPlugins(oneOptions.bun?.plugins, root, 'browser')),
        environmentAliases(root, oneOptions.alias),
        environmentGuard(oneOptions.environmentGuards),
        importMetaGlob(root, oneOptions.config?.tsConfigPaths !== false),
        rawResource(root, 'public'),
        postcssPlugin(root, mode),
        webAliases(resolveWebRenderer(root)),
        webPlatform(root, oneOptions.config?.tsConfigPaths !== false),
        ...environment.plugins,
      ],
      { name: 'dom', consumer: 'client', platform: 'web', mode },
    )
    return {
      plugin: host.plugin,
      define: { __DEV__: String(mode === 'development'), ...environment.define },
      oneStyles: environment.oneStyles,
    }
  }
  async function buildEntry(id: string) {
    const context = await browserContext()
    const result = await build({
      entrypoints: [entryPrefix + id],
      root,
      target: 'browser',
      conditions: oneOptions.bun?.conditions,
      format: 'esm',
      naming: { entry: 'index.[ext]', asset: 'asset-[hash].[ext]' },
      minify: mode === 'production',
      env: 'disable',
      plugins: [context.plugin],
      define: context.define,
    })
    if (!result.success)
      throw new AggregateError(result.logs, `One DOM build failed for ${entries.get(id)}`)
    const files = new Map<string, Blob>(
      result.outputs.map((output) => [basename(output.path), output]),
    )
    const extracted = context.oneStyles.stylesheet()
    if (extracted) {
      const existing = files.get('index.css')
      files.set(
        'index.css',
        new Blob(existing ? [existing, '\n', extracted] : [extracted], {
          type: 'text/css',
        }),
      )
    }
    const stylesheet = files.has('index.css')
      ? '<link rel="stylesheet" href="./index.css">'
      : ''
    files.set(
      'index.html',
      new Blob(
        [
          '<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">',
          stylesheet,
          '<style>html,body{margin:0}#one-dom-root{display:flow-root;width:100%;min-width:0}</style>',
          '<div id="one-dom-root"></div><script type="module" src="./index.js"></script>',
        ],
        { type: 'text/html; charset=utf-8' },
      ),
    )
    return files
  }
  return {
    native,
    async serve(path: string) {
      const match = /^\/_one\/dom\/(dom-[a-f0-9]{32})\/([^/]*)$/.exec(path)
      if (!match || !entries.has(match[1])) return
      const [, id, name] = match
      if (!name) {
        devPages.set(id, buildEntry(id))
      }
      return (await devPages.get(id))?.get(name || 'index.html')
    },
    async build(): Promise<Map<string, Blob>> {
      const assets = new Map<string, Blob>()
      if (!entries.size) return assets
      const paths: Record<string, string> = {}
      const ids = [...entries.keys()].sort()
      const pages = await Promise.all(ids.map(buildEntry))
      for (const [index, id] of ids.entries()) {
        paths[id] = id + '/index.html'
        for (const [file, content] of pages[index]) assets.set(id + '/' + file, content)
      }
      const hash = createHash('sha256').update(JSON.stringify(paths))
      for (const [file, content] of [...assets].sort(([a], [b]) => a.localeCompare(b))) {
        hash.update(file).update('\0').update(String(content.size)).update('\0')
        hash.update(Buffer.from(await content.arrayBuffer()))
      }
      assets.set(
        'manifest.json',
        new Blob(
          [
            JSON.stringify({
              protocolVersion: 1,
              buildId: hash.digest('hex'),
              entries: paths,
            }),
          ],
          { type: 'application/json' },
        ),
      )
      return assets
    },
  }
}
