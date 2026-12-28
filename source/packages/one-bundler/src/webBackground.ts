import { mkdirSync, readFileSync, renameSync, statSync, writeFileSync } from 'node:fs'
import { build, resolveSync } from 'bun'
import { backgroundClientSource, backgroundWorkerSource } from './backgroundWorker'
import { createBunPlugin } from './bun'
import { assetHash } from './hashedAssets'
import {
  basename,
  dirname,
  isAbsolute,
  join,
  modulePath,
  relative,
  resolve,
} from './hostPaths'
import { createModuleResolver } from './moduleResolver'
import { extractNativeBackground } from './nativeBackground'
import { parseSync, Visitor } from './oxc'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps, remapSourceMap, type FlatSourceMap } from './sourceMap'
import { virtualNamespace, type CompilerPlugin, type LoadedModule } from './types'
import type { BuildArtifact, BuildConfig } from 'bun'

export const webWorkerFilePattern = /^one-worker-[a-f0-9]{20}\.js$/

const clientModule = 'one-background-call.js'
const virtualPrefix = `${virtualNamespace}:`
const workerReferencePrefix = '/__one/worker-reference/'
const workerReference = /\/__one\/worker-reference\/(one-worker-[a-f0-9]{20}\.js)/g
const workerChunkName = 'one-worker-chunk'
const builtWorkerEntryName = '(?:virtual:)?(one-worker-[a-f0-9]{20})-[a-z0-9]+\\.js'
const builtWorkerEntry = new RegExp(`^${builtWorkerEntryName}$`)

function builtReferenceId(url: string) {
  return basename(url).replace(builtWorkerEntry, '$1.js')
}

function workerId(root: string, path: string, contents: string) {
  const key = assetHash(relative(root, path) + '\0' + contents, 20)
  return `one-worker-${key}.js`
}

type WorkerBuildOptions = {
  plugins: readonly CompilerPlugin[]
  define: Record<string, string>
  conditions?: string[]
  sourcemap?: boolean
}

export function createWebBackground(options: {
  root: string
  development: boolean
  basePath?: string
}) {
  const { root, development } = options
  const basePath = options.basePath ?? ''
  const prefix = development ? '/__one/background/' : '/assets/'
  const builtReference = new RegExp(
    `${workerReference.source}|${RegExp.escape(basePath + prefix)}(?:${workerChunkName}-[a-z0-9]+\\.js|${builtWorkerEntryName})`,
    'g',
  )
  const workers = new Map<string, string>()
  const workerUrls = new Map<string, string>()
  const browserWorkerImports = new Map<string, Map<string, string>>()
  const isolated = new Map<string, { importer: string; module: LoadedModule }>()
  // persist direct browser worker paths across dev-server restarts so an
  // already-open tab spawning `new Worker('/__one/background/one-worker-*.js')`
  // keeps working without 404ing or losing in-page state.
  const manifestPath = development
    ? join(root, '.one', 'web-background-workers.json')
    : null
  const persistedWorkers = new Map<string, string>()
  if (manifestPath && statSync(manifestPath, { throwIfNoEntry: false })?.isFile()) {
    try {
      const parsed: unknown = JSON.parse(readFileSync(manifestPath, 'utf8'))
      if (parsed && typeof parsed === 'object' && !Array.isArray(parsed)) {
        for (const [file, workerPath] of Object.entries(parsed)) {
          if (
            typeof workerPath !== 'string' ||
            !webWorkerFilePattern.test(file) ||
            !statSync(workerPath, { throwIfNoEntry: false })?.isFile()
          ) {
            continue
          }
          const contents = 'import ' + JSON.stringify(workerPath) + ';'
          if (workerId(root, workerPath, contents) !== file) continue
          persistedWorkers.set(file, workerPath)
          workers.set(file, contents)
        }
      }
    } catch (error) {
      void error
    }
  }
  function persistWorkers() {
    if (!manifestPath) return
    try {
      mkdirSync(dirname(manifestPath), { recursive: true })
      const tempPath = `${manifestPath}.${process.pid}.${Date.now()}.tmp`
      writeFileSync(tempPath, JSON.stringify(Object.fromEntries(persistedWorkers)))
      renameSync(tempPath, manifestPath)
    } catch (error) {
      void error
    }
  }
  function register(path: string, contents: string, persistPath?: string) {
    const file = workerId(root, path, contents)
    workers.set(file, contents)
    if (development && persistPath && persistedWorkers.get(file) !== persistPath) {
      persistedWorkers.set(file, persistPath)
      persistWorkers()
    }
    return development
      ? basePath + prefix + file
      : (workerUrls.get(file) ?? workerReferencePrefix + file)
  }
  function workerUrl(file: string) {
    const url = workerUrls.get(file)
    if (!url) throw new Error(`[one background] no output for ${file}`)
    return url
  }
  function link(contents: string, edits?: SourceEdits) {
    return contents.replace(workerReference, (reference, file: string, index: number) => {
      const url = workerUrl(file)
      edits?.overwrite(index, index + reference.length, url)
      return url
    })
  }
  async function assertLinked(outputs: readonly BuildArtifact[]) {
    for (const output of outputs) {
      if (!/\.(?:[cm]?js|css|html|json)$/.test(output.path)) continue
      const reference = (await output.text()).match(workerReference)?.[0]
      if (reference)
        throw new Error(`[one background] ${output.path} references ${reference}`)
    }
  }
  const plugin: CompilerPlugin = {
    name: 'one:web-background',
    resolve(specifier) {
      if (!specifier.startsWith('virtual:')) return
      const file = specifier.slice('virtual:'.length)
      if (file === clientModule || workers.has(file) || isolated.has(file))
        return { kind: 'virtual', id: file }
    },
    load: {
      filter:
        /^one-(?:worker-[a-f0-9]{20}\.js|background-[a-f0-9]{20}\.[jt]sx?|background-call\.js)$/,
      run(id, _environment, kind) {
        if (kind !== 'virtual') return
        if (id === clientModule) return { contents: backgroundClientSource, loader: 'js' }
        const entry = isolated.get(id)
        if (entry) return entry.module
        const source = workers.get(id)
        if (source) return { contents: source, loader: 'js' }
      },
    },
    transform: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      async run(module, id, environment, kind) {
        if (kind !== 'file' || typeof module.contents !== 'string') return
        const client = environment.consumer === 'client'
        let transformed: LoadedModule | undefined
        if (client && /['"]use background['"]/.test(module.contents)) {
          let name = '__oneBackgroundCall'
          while (module.contents.includes(name)) name += '_'
          const split = await extractNativeBackground(module, id, root, {
            clientImport: { specifier: `virtual:${clientModule}`, name },
            renderCall(entry) {
              const virtualFile = `${entry.file.slice(0, -3)}.${entry.module.loader}`
              isolated.set(virtualFile, entry)
              const url = register(
                `${id}/${entry.file}`,
                backgroundWorkerSource(`virtual:${virtualFile}`, entry.name),
              )
              return {
                worker: url,
                call: `${name}(${JSON.stringify(url)}, [...arguments], url => new Worker(url, { type: 'module' }))`,
              }
            },
          })
          transformed = split?.module
        }
        module = transformed ?? module
        const source = module.contents
        if (typeof source !== 'string') return
        let imports = browserWorkerImports.get(id)
        const browserWorker =
          (client || (!development && imports)) &&
          source.includes('Worker') &&
          source.includes('import.meta')
        if (!browserWorker) return transformed
        const { program, errors } = parseSync(
          id,
          source,
          /\.[cm]?js$/.test(id) ? { lang: 'jsx' } : undefined,
        )
        if (errors.length) throw new Error(`[one background] ${id}: ${errors[0].message}`)
        const code = new SourceEdits(source)
        new Visitor({
          NewExpression(node) {
            if (
              node.callee.type !== 'Identifier' ||
              !/^(?:Worker|SharedWorker)$/.test(node.callee.name)
            )
              return
            const [url, settings] = node.arguments
            if (
              url?.type !== 'NewExpression' ||
              url.callee.type !== 'Identifier' ||
              url.callee.name !== 'URL' ||
              url.arguments.length !== 2 ||
              settings?.type !== 'ObjectExpression' ||
              !settings.properties.some(
                (entry) =>
                  entry.type === 'Property' &&
                  !entry.computed &&
                  entry.key.type === 'Identifier' &&
                  entry.key.name === 'type' &&
                  entry.value.type === 'Literal' &&
                  entry.value.value === 'module',
              )
            )
              return
            const [specifier, base] = url.arguments
            if (
              specifier.type !== 'Literal' ||
              typeof specifier.value !== 'string' ||
              !specifier.value ||
              /^(?:[a-z][a-z\d+.-]*:|\/)/i.test(specifier.value) ||
              base.type !== 'MemberExpression' ||
              base.computed ||
              base.property.type !== 'Identifier' ||
              base.property.name !== 'url' ||
              base.object.type !== 'MetaProperty' ||
              base.object.meta.name !== 'import'
            )
              return
            let urlPath = imports?.get(specifier.value)
            if (client) {
              const directory = dirname(id)
              const relativeFile = resolve(directory, specifier.value)
              const path = statSync(relativeFile, { throwIfNoEntry: false })?.isFile()
                ? relativeFile
                : modulePath(resolveSync(specifier.value, directory))
              urlPath = register(path, 'import ' + JSON.stringify(path) + ';', path)
              if (!development) {
                if (!imports) {
                  imports = new Map()
                  browserWorkerImports.set(id, imports)
                }
                imports.set(specifier.value, urlPath)
              }
            } else {
              if (!urlPath) return
              urlPath = link(urlPath)
            }
            code.overwrite(specifier.start, specifier.end, JSON.stringify(urlPath))
            if (development)
              code.overwrite(base.start, base.end, 'globalThis.location.href')
          },
        }).visit(program)
        if (!code.hasChanged()) return transformed
        const map = code
          .generateMap({ source: id, includeContent: true, hires: true })
          .toString()
        return {
          ...module,
          contents: code.toString(),
          map: composeSourceMaps(map, module.map),
        }
      },
    },
  }
  async function bundle(
    options: WorkerBuildOptions & { files: readonly string[] },
    maps?: Map<string, FlatSourceMap>,
  ) {
    const resolveWorkerImport = createModuleResolver()({
      conditionNames: ['browser', 'import', 'default', ...(options.conditions ?? [])],
      extensions: ['.tsx', '.ts', '.jsx', '.js', '.mjs', '.cjs', '.json'],
      mainFields: ['browser', 'module', 'main'],
      aliasFields: ['browser'],
    })
    const workerImports: CompilerPlugin = {
      name: 'one:web-worker-imports',
      resolve(specifier, importer, environment, kind) {
        const id = importer.startsWith(virtualPrefix)
          ? importer.slice(virtualPrefix.length)
          : importer
        // the wrapper only imports the worker, so a package without side effects would drop it
        if (workers.has(id) && isAbsolute(specifier))
          return { kind: 'file', path: specifier }
        const entry = isolated.get(id)
        if (!entry) return
        for (const plugin of options.plugins) {
          const resolved = plugin.resolve?.(specifier, entry.importer, environment, kind)
          if (resolved) return resolved
        }
        const resolved = resolveWorkerImport(entry.importer, specifier)
        if (resolved.path) return { kind: 'file', path: resolved.path }
        if (resolved.ignored) return { kind: 'virtual', id: 'one-worker-empty.js' }
        throw new Error(`[one background] ${resolved.error}`)
      },
      load: {
        filter: /^one-worker-empty\.js$/,
        run(_id, _environment, kind) {
          if (kind === 'virtual') return { contents: 'export default {}', loader: 'js' }
        },
      },
    }
    const host = createBunPlugin([workerImports, ...options.plugins], {
      name: 'client',
      consumer: 'client',
      mode: development ? 'development' : 'production',
      platform: 'web',
    })
    const buildOptions: BuildConfig & { modulePreload: boolean } = {
      target: 'browser',
      conditions: options.conditions,
      format: 'esm',
      entrypoints: options.files.map((file) => `virtual:${file}`),
      sourcemap: maps ? 'external' : 'none',
      splitting: !development,
      modulePreload: false,
      naming: {
        entry: development ? '[name].[ext]' : '[name]-[hash].[ext]',
        chunk: `${workerChunkName}-[hash].[ext]`,
        asset: '[name]-[hash].[ext]',
      },
      publicPath: development ? undefined : basePath + prefix,
      minify: !development,
      define: options.define,
      plugins: [host.plugin],
      env: 'disable',
    }
    const result = await build(buildOptions)
    if (!result.success)
      throw new AggregateError(result.logs, 'background worker build failed')
    if (maps) {
      for (const output of result.outputs) {
        if (output.path.endsWith('.js') && output.sourcemap) {
          const map = host.mapOutput(await output.sourcemap.json())
          maps.set(builtReferenceId(output.path), map)
        }
      }
    }
    return result.outputs
  }

  async function emit(assets: Map<string, Blob>, options: WorkerBuildOptions) {
    const maps = options.sourcemap ? new Map<string, FlatSourceMap>() : undefined
    const bundled = new Map<
      string,
      { code: string; type: string; references: string[] }
    >()
    let files = [...workers.keys()].filter((file) => !workerUrls.has(file))
    if (!files.length) return false
    while (files.length) {
      const entries = new Set(files)
      for (const output of await bundle({ ...options, files }, maps)) {
        if (output.kind === 'sourcemap') continue
        const filename = basename(output.path).replace(/^virtual:/, '')
        const entryId = builtReferenceId(output.path)
        const isEntry = output.kind === 'entry-point' && entries.delete(entryId)
        if (isEntry || (output.kind === 'chunk' && filename.endsWith('.js'))) {
          const id = isEntry ? entryId : filename
          if (workerUrls.has(id)) continue
          const code = await output.text()
          bundled.set(id, {
            code,
            type: output.type,
            references: Array.from(code.matchAll(builtReference), ([url]) => url)
              .filter((url) => url !== workerReferencePrefix + id)
              .map(builtReferenceId),
          })
        } else {
          assets.set(prefix + filename, output)
        }
      }
      if (entries.size)
        throw new Error(`[one background] no output for ${[...entries].join(', ')}`)
      files = [...workers.keys()].filter(
        (file) => !workerUrls.has(file) && !bundled.has(file),
      )
    }

    // linking changes generated columns, and the final filename depends on the linked code.
    function rewrite(id: string, code: string, resolveUrl: (url: string) => string) {
      const map = maps?.get(id)
      if (!map) return code.replace(builtReference, resolveUrl)
      const edits = new SourceEdits(code)
      for (const match of code.matchAll(builtReference)) {
        edits.overwrite(match.index, match.index + match[0].length, resolveUrl(match[0]))
      }
      if (!edits.hasChanged()) return code
      const linked = remapSourceMap(edits.generateMap({ hires: true }), () => ({ map }))
      linked.debugId = map.debugId
      maps?.set(id, linked)
      return edits.toString()
    }
    function publish(id: string, filename: string, code: string, type: string) {
      const path = prefix + filename
      assets.set(path, new Blob([code], { type }))
      const map = maps?.get(id)
      if (map) {
        map.file = basename(filename)
        const blob = new Blob([JSON.stringify(map)], { type: 'application/json' })
        assets.set(path + '.map', blob)
      }
      workerUrls.set(id, basePath + path)
    }
    while (bundled.size) {
      let progressed = false
      for (const [id, { code, type, references }] of bundled) {
        if (references.some((file) => bundled.has(file))) continue
        const contents = rewrite(id, code, (url) => {
          const file = builtReferenceId(url)
          return file === id ? '' : workerUrl(file)
        })
        const name = webWorkerFilePattern.test(id) ? 'one-worker' : workerChunkName
        publish(id, `${name}-${assetHash(contents, 20)}.js`, contents, type)
        bundled.delete(id)
        progressed = true
      }
      if (progressed) continue

      // the smallest reachable set is a cycle without unresolved external dependencies
      let cycle = bundled
      for (const [id, artifact] of bundled) {
        const reachable = new Map([[id, artifact]])
        for (const { references } of reachable.values()) {
          for (const file of references) {
            const dependency = bundled.get(file)
            if (dependency) reachable.set(file, dependency)
          }
        }
        if (reachable.size < cycle.size) cycle = reachable
      }
      const members = [...cycle]
        .sort(([a], [b]) => a.localeCompare(b))
        .map(([id, { code, type }]) => {
          const contents = rewrite(id, code, (url) => {
            const file = builtReferenceId(url)
            return cycle.has(file) ? `./${file}` : workerUrl(file)
          })
          return { id, contents, type }
        })
      const directory = assetHash(JSON.stringify(members), 20)
      for (const { id, contents, type } of members) {
        publish(id, `${directory}/${id}`, contents, type)
        bundled.delete(id)
      }
    }
    return true
  }
  return { plugin, workers, prefix, register, bundle, emit, link, assertLinked }
}
