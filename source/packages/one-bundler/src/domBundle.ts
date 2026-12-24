import { createHash } from 'node:crypto'
import { realpathSync } from 'node:fs'
import { basename, relative } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { build, Glob, Transpiler } from 'bun'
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

const entryPrefix = 'virtual:one-dom-entry/'
const sourceFiles = /\.[cm]?[jt]sx?$/
// whitespace, comments, and the string statements of a directive prologue
const prologueToken = /\s+|\/\/[^\n]*|\/\*[\s\S]*?\*\/|(['"])([^'"\\\n]*)\1\s*;?/y

function hasDOMDirective(contents: string) {
  for (let index = 0; index < contents.length; ) {
    prologueToken.lastIndex = index
    const token = prologueToken.exec(contents)
    if (!token) return false
    if (token[2] === 'use dom') return true
    index = prologueToken.lastIndex
  }
  return false
}

function pageHTML(head: string, body: string) {
  return (
    '<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">' +
    head +
    '<style>html,body{margin:0}#one-dom-root{display:flow-root;width:100%;min-width:0}</style>' +
    '<div id="one-dom-root"></div>' +
    body
  )
}

// a release page carries its script, styles and assets, so every platform's web view loads it as one document
async function inlinePage(files: Map<string, Blob>) {
  let script = (await files.get('index.js')?.text()) ?? ''
  let styles = (await files.get('index.css')?.text()) ?? ''
  for (const [name, file] of files) {
    if (name.startsWith('index.')) continue
    const url = `data:${file.type || 'application/octet-stream'};base64,${Buffer.from(await file.arrayBuffer()).toString('base64')}`
    script = script.replaceAll('./' + name, url)
    styles = styles.replaceAll('./' + name, url)
  }
  return pageHTML(
    styles && `<style>${styles.replaceAll('</style', '<\\/style')}</style>`,
    `<script type="module">${script.replaceAll('</script', '<\\/script')}</script>`,
  )
}

export function createDOMBundle(
  root: string,
  oneOptions: OneProjectOptions,
  mode: 'development' | 'production',
  projectRoutes?: ProjectRoutes,
) {
  root = realpathSync(root)
  const entries = new Map<string, string>()
  const devPages = new Map<string, Promise<Map<string, Blob>>>()
  let discovery: Promise<ProjectRoutes> | undefined
  const native: CompilerPlugin = {
    name: 'one:dom-proxy',
    transform: {
      filter: sourceFiles,
      async run(module, file, _environment, kind) {
        const contents = module.contents
        if (kind !== 'file' || typeof contents !== 'string' || !hasDOMDirective(contents))
          return
        const fail = (reason: string): never => {
          throw new Error(`[one/use-dom] ${file}: ${reason}`)
        }
        const routes =
          projectRoutes ?? (await (discovery ??= loadProjectRoutes(root, oneOptions)))
        const route = relative(routes.directory, file).replaceAll('\\', '/')
        const ignored = (oneOptions.router?.ignoredRouteFiles ?? []).some((pattern) =>
          new Glob(pattern).match(route),
        )
        if (!route.startsWith('../') && !ignored)
          fail('"use dom" is for components; move it out of the routes directory')
        const { exports } = new Transpiler({ loader: 'tsx' }).scan(contents)
        if (exports.length !== 1 || exports[0] !== 'default')
          fail('export one default component, plus types only')
        const path = realpathSync(file)
        const identity = posixSeparators(relative(root, path))
        const id =
          'dom-' + createHash('sha256').update(identity).digest('hex').slice(0, 32)
        entries.set(id, path)
        const page =
          mode === 'production'
            ? `{html:${JSON.stringify(await inlinePage(await buildEntry(id)))}}`
            : `{url:new URL(${JSON.stringify(`/_one/dom/${id}/`)},process.env.ONE_SERVER_URL).href}`
        return {
          loader: 'js',
          contents: `import {createDOMComponent} from 'one/dom/native';export default createDOMComponent(${JSON.stringify(id)},${page})`,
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
    files.set(
      'index.html',
      new Blob(
        [
          pageHTML(
            files.has('index.css') ? '<link rel="stylesheet" href="./index.css">' : '',
            '<script type="module" src="./index.js"></script>',
          ),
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
  }
}
