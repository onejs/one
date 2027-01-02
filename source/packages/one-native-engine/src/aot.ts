import { createHash } from 'node:crypto'
import { existsSync, readFileSync, realpathSync, statSync } from 'node:fs'
import { mkdir, rename, rm, writeFile } from 'node:fs/promises'
import { basename, dirname, join, modulePath, resolve } from '@one/bundler/host-paths'
import {
  createModuleResolver,
  type ModuleResolveOptions,
} from '@one/bundler/module-resolver'
import {
  oxcErrorText,
  parseSync,
  Visitor,
  type ExportNamedDeclaration,
  type ImportDeclaration,
} from '@one/bundler/oxc'
import { SourceEdits } from '@one/bundler/source-edits'
import { platformSuffixes } from '@one/route-manifest'
import { composeSourceMaps } from '../../one-bundler/src/sourceMap'
import { jsonArray, jsonObject, jsonRecord, jsonString } from './json'
import type { NativeAotGraph, NativeAotModule } from './types'

const nativeAotPrelude = [
  'performance',
  'console',
  'setTimeout',
  'clearTimeout',
  'setInterval',
  'clearInterval',
  'setImmediate',
  'clearImmediate',
  'requestAnimationFrame',
  'cancelAnimationFrame',
  'queueMicrotask',
  'WebSocket',
  'global',
]
  .map((name) => `globalThis.${name}=globalThis.${name};`)
  .join('\n')

const typeEdge = '\0type:'
const esmKeywordValues = new Set(['null', 'true', 'false', 'undefined', 'void'])
const emittedModulesVersion = 3

type EmittedModule = {
  key: string
  map: string
  files: Record<string, string>
  jsx: Record<string, string>
}

function fileStamp(file: string) {
  const stat = statSync(file, { bigint: true, throwIfNoEntry: false })
  return stat && [stat.dev, stat.ino, stat.size, stat.mtimeNs, stat.ctimeNs].join(':')
}

function emittedModule(value: unknown): value is EmittedModule {
  return (
    jsonObject(value) &&
    jsonString(value.key) &&
    jsonString(value.map) &&
    jsonRecord(value.files, jsonString) &&
    jsonRecord(value.jsx, jsonString)
  )
}

// convert a typed commonjs overlay (e.g. react, react/jsx-runtime, react/compiler-runtime,
// scheduler, react-reconciler) into named esm exports so bun aot proves direct calls across
// every static importer while cjs require() callers still share the same singleton via the wrapper.
function promoteTypedCjsOverlay(
  source: string,
  reactImplPath?: string,
): { code: string; defaultOnly: boolean } | null {
  if (/^\s*export\s/m.test(source)) return null
  if (/^module\.exports\s*=\s*function\b/m.test(source)) {
    const code = source
      .replace(/^module\.exports\s*=\s*function\b/m, 'export default function')
      .replace(
        /^module\.exports\.default\s*=\s*module\.exports;\s*\nObject\.defineProperty\(module\.exports,\s*["']__esModule["'],\s*\{\s*value:\s*(?:!0|true)\s*\}\);/m,
        '',
      )
    if (/\bmodule\.exports\b/.test(code)) return null
    return { code, defaultOnly: true }
  }
  const defaultEntries: string[] = []
  let rewritten = source
  if (reactImplPath) {
    rewritten = rewritten.replace(
      /var ReactSharedInternals:[^=]+=\s*require\((["'])[^"']+\1\)\.__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE;/,
      `import { __CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE as ReactSharedInternals } from ${JSON.stringify(reactImplPath)};`,
    )
  }
  rewritten = rewritten.replace(
    /^exports\.([A-Za-z_$][\w$]*)\s*=\s*([A-Za-z_$][\w$]*);$/gm,
    (full, name: string, rhs: string) => {
      if (esmKeywordValues.has(rhs)) return full
      defaultEntries.push(name === rhs ? name : `${name}: ${rhs}`)
      return name === rhs ? `export { ${name} };` : `export { ${rhs} as ${name} };`
    },
  )
  rewritten = rewritten.replace(
    /^exports\.([A-Za-z_$][\w$]*)\s*=/gm,
    (_full, name: string) => {
      defaultEntries.push(name)
      return `export const ${name} =`
    },
  )
  if (!defaultEntries.length || /\b(?:exports|module)\./.test(rewritten)) return null
  // expose default object matching cjs interop for `import React from 'react'`
  const defaultExport = `\nexport default { ${defaultEntries.join(', ')} };\n`
  return { code: rewritten + defaultExport, defaultOnly: false }
}

function inlineTypeImports(node: ImportDeclaration) {
  return node.specifiers.flatMap((item) =>
    item.type === 'ImportSpecifier' && item.importKind === 'type' ? [item] : [],
  )
}

function namedExportKinds(node: ExportNamedDeclaration) {
  if (node.exportKind === 'type') return { types: true, values: false }
  const types = node.specifiers.filter((specifier) => specifier.exportKind === 'type')
  return {
    types: types.length > 0,
    values: types.length === 0 || types.length < node.specifiers.length,
  }
}

// metro and bun's js loader accept jsx in .js files
const parseOptions = (module: NativeAotModule) =>
  module.loader === 'js' ? { lang: 'jsx' as const } : undefined

function importedSpecifiers(module: NativeAotModule) {
  const parsed = parseSync(
    `${module.id}.${module.loader}`,
    module.contents,
    parseOptions(module),
  )
  const specifiers = new Set<string>()
  new Visitor({
    ImportDeclaration(node) {
      const { source } = node
      const types = inlineTypeImports(node).length
      if (node.importKind === 'type' || types) specifiers.add(typeEdge + source.value)
      if (node.importKind !== 'type' && (!types || types < node.specifiers.length))
        specifiers.add(source.value)
    },
    ExportNamedDeclaration(node) {
      if (!node.source) return
      const { types, values } = namedExportKinds(node)
      if (types) specifiers.add(typeEdge + node.source.value)
      if (values) specifiers.add(node.source.value)
    },
    ExportAllDeclaration(node) {
      specifiers.add((node.exportKind === 'type' ? typeEdge : '') + node.source.value)
    },
    TSImportType(node) {
      specifiers.add(typeEdge + node.source.value)
    },
  }).visit(parsed.program)
  for (const reference of module.contents.matchAll(
    /^\/\/\/\s*<reference\s+path=["']([^"']+)["']/gm,
  ))
    specifiers.add(reference[1])
  return [...specifiers]
}

const packageModule = (module: NativeAotModule) =>
  (module.sourcePath ?? module.id).includes('/node_modules/')

// the names an es module exports, or null when its own source does not list them all
function exportedNames(module: NativeAotModule) {
  if (module.format === 'cjs' || module.loader === 'json') return null
  const { module: syntax } = parseSync(
    `${module.id}.${module.loader}`,
    module.contents,
    parseOptions(module),
  )
  const exports = syntax.staticExports.flatMap(({ entries }) => entries)
  // typescript can also export with `export =`, which is no static export
  const unlisted = module.loader === 'js' ? !syntax.hasModuleSyntax : !exports.length
  if (unlisted || exports.some(({ exportName }) => exportName.kind === 'None'))
    return null
  return new Set(
    exports.map(({ exportName }) =>
      exportName.kind === 'Default' ? 'default' : (exportName.name ?? ''),
    ),
  )
}

const moduleStem = (path: string) =>
  basename(path).replace(
    /(?:\.(?:native|desktop|ios|android|macos|linux|windows|esm))?\.[cm]?[jt]sx?$/,
    '',
  )

export function nativeTypeScriptSource(file: string, platform: string): string {
  if (!/\.[cm]?js$/.test(file)) return file
  const mapFile = file + '.map'
  if (existsSync(mapFile)) {
    const map: unknown = JSON.parse(readFileSync(mapFile, 'utf8'))
    if (
      map &&
      typeof map === 'object' &&
      'sources' in map &&
      Array.isArray(map.sources)
    ) {
      const root =
        'sourceRoot' in map && typeof map.sourceRoot === 'string' ? map.sourceRoot : ''
      const sources = map.sources
        .filter(
          (source): source is string =>
            typeof source === 'string' && /(?<!\.d)\.tsx?$/.test(source),
        )
        .map((source) => resolve(dirname(file), root, source))
        .filter(existsSync)
      // only a file transpiled alone: a bundled entry maps to the one source its own code came from
      if (sources.length === 1 && moduleStem(sources[0]!) === moduleStem(file))
        return sources[0]
    }
  }
  let directory = dirname(file)
  while (directory !== dirname(directory)) {
    const manifest = join(directory, 'package.json')
    if (existsSync(manifest)) {
      const pkg: unknown = JSON.parse(readFileSync(manifest, 'utf8'))
      if (
        !pkg ||
        typeof pkg !== 'object' ||
        !('source' in pkg) ||
        typeof pkg.source !== 'string'
      )
        return file
      const built = file.slice(directory.length + 1)
      const relative = built.replace(
        /^(?:dist(?:\/(?:esm|cjs|mjs|commonjs|module))?|lib\/(?:module|commonjs|src))\//,
        '',
      )
      if (relative === built) return file
      const stem = relative.replace(
        /(?:\.(?:native|desktop|ios|android|macos|linux|windows|esm))?\.[cm]?js$/,
        '',
      )
      const declared = resolve(directory, pkg.source)
      const sourceRoot =
        existsSync(declared) && statSync(declared).isDirectory()
          ? declared
          : dirname(declared)
      for (const suffix of [
        ...platformSuffixes(platform).flatMap((suffix) => [
          `.${suffix}.tsx`,
          `.${suffix}.ts`,
        ]),
        '.tsx',
        '.ts',
      ]) {
        const source = join(sourceRoot, stem + suffix)
        if (existsSync(source)) return source
      }
      return file
    }
    directory = dirname(directory)
  }
  return file
}

export async function writeNativeAotGraph(
  graph: NativeAotGraph,
  output: string,
  hostPrelude?: NativeAotModule,
  reactNative = false,
) {
  const receipt = join(output, 'aot-emitted-modules.json')
  const lastEmit: unknown =
    existsSync(receipt) && JSON.parse(readFileSync(receipt, 'utf8'))
  const previous = jsonObject(lastEmit) ? lastEmit : {}
  const previousSpecifiers = jsonObject(previous.specifiers) ? previous.specifiers : {}
  const previousModules = jsonObject(previous.modules) ? previous.modules : {}
  const specifierCache: Record<string, string[]> = {}
  const typeResolveOptions = {
    extensions: ['.ts', '.tsx', '.d.ts', '.mts', '.cts'],
    conditionNames: ['types', 'import', 'default'],
    mainFields: ['types', 'typings'],
    exportsFields: [],
    extensionAlias: {
      '.js': ['.ts', '.tsx', '.d.ts'],
      '.mjs': ['.mts', '.d.mts'],
      '.cjs': ['.cts', '.d.cts'],
    },
  } satisfies ModuleResolveOptions
  const create = createModuleResolver()
  const typeResolver = create(typeResolveOptions)
  const publishedTypeResolver = create({
    ...typeResolveOptions,
    exportsFields: ['exports'],
  })
  const sourcesToWrite = hostPrelude ? [hostPrelude, ...graph.modules] : graph.modules
  const modules: NativeAotModule[] = sourcesToWrite.map((module) => ({
    ...module,
    dependencies: { ...module.dependencies },
  }))
  const bySource = new Map<string, string>()
  const bySpecifier = new Map<string, Set<string>>()
  const canonical = new Map<string, string>()
  const canonicalPath = (file: string) => {
    let path = canonical.get(file)
    if (path === undefined) {
      path = existsSync(file) ? modulePath(realpathSync(file)) : file
      canonical.set(file, path)
    }
    return path
  }
  for (const module of modules) {
    bySource.set(canonicalPath(module.sourcePath ?? module.id), module.id)
    bySource.set(canonicalPath(module.id), module.id)
    for (const [specifier, target] of Object.entries(module.dependencies)) {
      if (
        specifier.startsWith('.') ||
        specifier.startsWith('/') ||
        specifier.startsWith('\0')
      )
        continue
      const targets = bySpecifier.get(specifier) ?? new Set<string>()
      targets.add(target)
      bySpecifier.set(specifier, targets)
    }
  }
  for (const [index, module] of modules.entries()) {
    if (module.loader !== 'ts' && module.loader !== 'tsx') continue
    const scanKey = createHash('sha256')
      .update(`${emittedModulesVersion}\0${module.loader}\0`)
      .update(module.contents)
      .digest('hex')
    const cached = previousSpecifiers[scanKey]
    const specifiers = jsonArray(cached, jsonString) ? cached : importedSpecifiers(module)
    specifierCache[scanKey] = specifiers
    for (const key of specifiers) {
      const typeOnly = key.startsWith(typeEdge)
      const specifier = typeOnly ? key.slice(typeEdge.length) : key
      // bun recognizes intrinsic types such as int32 by their original module name.
      if (specifier === 'bun' || module.dependencies[key]) continue
      if (!typeOnly) {
        const shared = bySpecifier.get(specifier)
        if (shared?.size === 1) {
          module.dependencies[key] = [...shared][0]
          continue
        }
        const published = module.dependencies[specifier.replace(/\.[cm]?tsx?$/, '.js')]
        if (published) {
          module.dependencies[key] = published
          continue
        }
      }
      const importer = module.sourcePath ?? module.id
      const resolver =
        typeOnly || index >= sourcesToWrite.length ? publishedTypeResolver : typeResolver
      let type = resolver(importer, specifier)
      // a host prelude's runtime import may name a package subpath only its exports map declares
      if (!typeOnly && (!type.path || !/\.[cm]?tsx?$/.test(type.path)))
        type = publishedTypeResolver(importer, specifier)
      if (
        (!type.path || !/\.[cm]?tsx?$/.test(type.path)) &&
        !specifier.startsWith('.') &&
        !specifier.startsWith('/') &&
        !specifier.startsWith('node:')
      )
        type = resolver(importer, '@types/' + specifier.replace(/^@([^/]+)\//, '$1__'))
      if (!type.path || !/\.[cm]?tsx?$/.test(type.path)) continue
      const path = canonicalPath(type.path)
      let id = bySource.get(path)
      if (!id) {
        id = path
        bySource.set(path, id)
        modules.push({
          id,
          sourcePath: path,
          contents: readFileSync(path, 'utf8'),
          loader: path.endsWith('.tsx') ? 'tsx' : 'ts',
          dependencies: {},
        })
      }
      module.dependencies[key] = id
    }
  }
  const sources = join(output, 'node_modules', 'one-native-aot')
  await mkdir(sources, { recursive: true })
  await writeFile(
    join(sources, 'package.json'),
    // no module type: node interop would make a default import of babel commonjs its exports object
    JSON.stringify({ name: 'one-native-aot' }),
  )
  const files = new Map(
    modules.map((module) => [
      module.id,
      `${createHash('sha256').update(module.id).digest('hex')}.${/\.d\.[cm]?ts$/.test(module.sourcePath ?? module.id) ? 'd.ts' : module.format === 'cjs' && module.loader === 'js' ? 'cjs' : module.loader}`,
    ]),
  )
  // detect cjs production-selector wrappers around typed overlays (react, jsx-runtime,
  // compiler-runtime, scheduler, react-reconciler) and promote those overlays to esm
  const byId = new Map(modules.map((module) => [module.id, module]))
  const promotedOverlays = new Map<string, { code: string; defaultOnly: boolean }>()
  const esmWrapperTarget = new Map<string, string>()
  const wrapperDelegates = new Map<string, { targetFile: string; defaultOnly: boolean }>()
  const reactProdModule = modules.find(
    (m) =>
      m.loader === 'ts' &&
      m.sourcePath !== undefined &&
      m.sourcePath !== m.id &&
      m.id.endsWith('/node_modules/react/cjs/react.production.js'),
  )
  const reactProdFile = reactProdModule ? files.get(reactProdModule.id) : undefined
  const productionJS = new Bun.Transpiler({
    loader: 'js',
    define: graph.define,
    minifyWhitespace: true,
  })
  for (const module of modules) {
    if (module.format !== 'cjs' || module.loader !== 'js') continue
    const edges = Object.entries(module.dependencies)
    if (edges.length !== 1) continue
    const [specifier, id] = edges[0]!
    const target = byId.get(id)
    if (
      !target ||
      target.loader !== 'ts' ||
      !target.sourcePath ||
      target.sourcePath === target.id
    )
      continue
    // both standalone delegates and folded production selectors must only forward the module.
    const forward = `module.exports = require(${JSON.stringify(specifier)})`
    const compiled = productionJS.transformSync(module.contents)
    if (
      compiled !== productionJS.transformSync(forward) &&
      compiled !== productionJS.transformSync(`if (true) { ${forward} }`)
    )
      continue
    let promoted = promotedOverlays.get(target.id)
    if (!promoted) {
      const next = promoteTypedCjsOverlay(
        target.contents,
        reactProdFile && target.id !== reactProdModule?.id
          ? './' + reactProdFile
          : undefined,
      )
      if (!next) continue
      promoted = next
      promotedOverlays.set(target.id, promoted)
    }
    esmWrapperTarget.set(module.id, target.id)
    wrapperDelegates.set(module.id, {
      targetFile: files.get(target.id)!,
      defaultOnly: promoted.defaultOnly,
    })
  }
  const exportNames = new Map<string, Set<string> | null>()
  const exportsOf = (module: NativeAotModule) => {
    const known = exportNames.get(module.id)
    if (known !== undefined) return known
    const names = exportedNames(module)
    exportNames.set(module.id, names)
    return names
  }
  const contentHashes = new Map<string, string>()
  const contentsHash = (id: string) => {
    let hash = contentHashes.get(id)
    if (!hash) {
      hash = Bun.hash(byId.get(id)?.contents ?? '').toString(36)
      contentHashes.set(id, hash)
    }
    return hash
  }
  const inventory = []
  const sourceMaps: Record<string, string> = {}
  const emitted: Record<string, EmittedModule> = {}
  const selectedImport = (target: string) =>
    files.get(esmWrapperTarget.get(target) ?? target)
  const uniqueSpecifier = (specifier: string) => {
    const targets = bySpecifier.get(specifier)
    return targets?.size === 1 ? [...targets][0] : undefined
  }
  for (const [index, module] of modules.entries()) {
    const file = files.get(module.id)!
    const runtimeModule = index < sourcesToWrite.length
    const promotedOverlay = promotedOverlays.get(module.id)
    const wrapperDelegate = wrapperDelegates.get(module.id)
    const rawContents = promotedOverlay
      ? promotedOverlay.code
      : wrapperDelegate
        ? `module.exports = require(${JSON.stringify('./' + wrapperDelegate.targetFile)})${wrapperDelegate.defaultOnly ? '.default' : ''};\n`
        : module.contents
    const sha256 = createHash('sha256').update(rawContents).digest('hex')
    inventory.push({
      id: module.id,
      sourcePath: module.sourcePath,
      file,
      loader: module.loader,
      runtime: runtimeModule,
      sha256,
    })
    const jsxTarget = (specifier: string) => {
      const id = module.dependencies[specifier] ?? uniqueSpecifier(specifier)
      return id ? selectedImport(id) : undefined
    }
    const key = createHash('sha256')
      .update(
        JSON.stringify([
          emittedModulesVersion,
          sha256,
          module.sourcePath ?? module.id,
          module.map,
          runtimeModule,
          Object.entries(module.dependencies).map(([specifier, target]) => [
            specifier,
            files.get(target),
            selectedImport(target),
            packageModule(module) ? contentsHash(target) : undefined,
          ]),
        ]),
      )
      .digest('hex')
    const cached = previousModules[file]
    if (
      emittedModule(cached) &&
      cached.key === key &&
      cached.files[file] &&
      Object.entries(cached.files).every(
        ([name, stamp]) => fileStamp(join(sources, name)) === stamp,
      ) &&
      Object.entries(cached.jsx).every(
        ([name, target]) => (jsxTarget(name) ?? '') === target,
      )
    ) {
      emitted[file] = cached
      if (cached.map) sourceMaps[file] = cached.map
      continue
    }
    const written: Record<string, string> = {}
    const jsxTargets: Record<string, string> = {}
    const writeSource = async (name: string, contents: string) => {
      const path = join(sources, name)
      await writeFile(path, contents)
      written[name] = fileStamp(path)!
    }
    if (module.loader === 'json') {
      await writeSource(file, rawContents)
      emitted[file] = { key, map: '', files: written, jsx: jsxTargets }
      continue
    }
    const parsed = parseSync(file, rawContents, parseOptions(module))
    if (parsed.errors.length)
      throw new Error(`${module.id}:${oxcErrorText(rawContents, parsed.errors)}`)
    const code = new SourceEdits(rawContents)
    for (const reference of rawContents.matchAll(
      /^\/\/\/\s*<reference\s+path=["']([^"']+)["']/gm,
    )) {
      const target = module.dependencies[reference[1]]
      const selected = target ? files.get(target) : undefined
      if (selected) {
        const start = reference.index + reference[0].indexOf(reference[1])
        code.overwrite(start, start + reference[1].length, './' + selected)
      }
    }
    const commonjs = parsed.program.body.some(
      (node) => node.type === 'TSExportAssignment',
    )
    const emittedPath = (target: string, kind?: 'import' | 'require' | 'type') => {
      const resolved =
        kind === 'import' ? (esmWrapperTarget.get(target) ?? target) : target
      const selected = files.get(resolved)
      if (!selected) throw new Error(`AoT source missing: ${target} from ${module.id}`)
      return './' + selected
    }
    const replace = (
      literal: { start: number; end: number; value: unknown },
      kind: 'import' | 'require' | 'type',
    ) => {
      if (typeof literal.value !== 'string' || literal.value === 'bun') return
      const prefix = kind === 'type' ? typeEdge : kind === 'require' ? '\0require:' : ''
      const target =
        module.dependencies[prefix + literal.value] ?? module.dependencies[literal.value]
      if (target)
        code.overwrite(
          literal.start,
          literal.end,
          JSON.stringify(emittedPath(target, kind)),
        )
    }
    let hasJsx = false
    new Visitor({
      JSXElement() {
        hasJsx = true
      },
      ImportDeclaration(node) {
        const { source } = node
        const inline = inlineTypeImports(node)
        const typeTarget = module.dependencies[typeEdge + source.value]
        if (node.importKind === 'type') {
          replace(source, 'type')
          return
        }
        if (inline.length && inline.length === node.specifiers.length) {
          if (typeTarget) {
            const types = inline.map((item) =>
              rawContents.slice(item.imported.start, item.end),
            )
            code.overwrite(
              node.start,
              source.start,
              `import type { ${types.join(', ')} } from `,
            )
          }
          replace(source, 'type')
          return
        }
        if (
          commonjs &&
          node.specifiers.length === 1 &&
          node.specifiers[0].type === 'ImportNamespaceSpecifier'
        ) {
          const target = module.dependencies[node.source.value]
          const selected = target ? files.get(target) : undefined
          code.overwrite(
            node.start,
            node.end,
            `import ${node.specifiers[0].local.name} = require(${JSON.stringify(selected ? './' + selected : node.source.value)});`,
          )
          return
        }
        replace(source, 'import')
        const separateTypes =
          inline.length > 0 &&
          !!typeTarget &&
          typeTarget !== module.dependencies[source.value]
        const provider = packageModule(module)
          ? byId.get(module.dependencies[source.value] ?? '')
          : undefined
        const values = []
        const named = []
        // as in metro, a package that imports a name its module lacks gets undefined, which it may test for
        const missing = []
        for (const item of node.specifiers) {
          const text = rawContents.slice(item.start, item.end)
          if (item.type !== 'ImportSpecifier') values.push(text)
          else if (item.importKind === 'type') {
            if (!separateTypes) named.push(text)
          } else if (
            provider &&
            exportsOf(provider)?.has(
              item.imported.type === 'Identifier'
                ? item.imported.name
                : item.imported.value,
            ) === false
          )
            missing.push(item.local.name)
          else named.push(text)
        }
        if (!separateTypes && !missing.length) return
        if (named.length) values.push(`{ ${named.join(', ')} }`)
        code.overwrite(
          node.start,
          source.start,
          values.length ? `import ${values.join(', ')} from ` : 'import ',
        )
        for (const name of missing)
          code.appendLeft(
            node.end,
            `\nvar ${name}${/^tsx?$/.test(module.loader) ? ': any' : ''};`,
          )
        if (separateTypes) {
          const types = inline.map((item) =>
            rawContents.slice(item.imported.start, item.end),
          )
          code.appendLeft(
            node.end,
            `\nimport type { ${types.join(', ')} } from ${JSON.stringify(emittedPath(typeTarget))};`,
          )
        }
      },
      ExportNamedDeclaration(node) {
        const { source } = node
        if (!source) return
        const { types, values } = namedExportKinds(node)
        if (!values) {
          if (node.exportKind !== 'type') {
            const exports = node.specifiers.map((specifier) =>
              rawContents.slice(specifier.local.start, specifier.end),
            )
            code.overwrite(
              node.start,
              source.start,
              `export type { ${exports.join(', ')} } from `,
            )
          }
          replace(source, 'type')
          return
        }
        replace(source, 'import')
        const typeTarget = module.dependencies[typeEdge + source.value]
        if (!types || !typeTarget || typeTarget === module.dependencies[source.value])
          return

        const typeSpecifiers = []
        const valueSpecifiers = []
        for (const specifier of node.specifiers) {
          const text = rawContents.slice(specifier.local.start, specifier.end)
          if (specifier.exportKind === 'type') typeSpecifiers.push(text)
          else valueSpecifiers.push(text)
        }
        code.overwrite(
          node.specifiers[0].start,
          node.specifiers[node.specifiers.length - 1].end,
          valueSpecifiers.join(', '),
        )
        code.appendLeft(
          node.end,
          `\nexport type { ${typeSpecifiers.join(', ')} } from ${JSON.stringify(emittedPath(typeTarget))};`,
        )
      },
      ExportAllDeclaration(node) {
        replace(node.source, node.exportKind === 'type' ? 'type' : 'import')
      },
      ImportExpression(node) {
        if (node.source.type === 'Literal') replace(node.source, 'import')
      },
      TSImportType(node) {
        replace(node.source, 'type')
      },
      CallExpression(node) {
        if (
          node.callee.type === 'Identifier' &&
          node.callee.name === 'require' &&
          node.arguments[0]?.type === 'Literal'
        )
          replace(node.arguments[0], 'require')
      },
    }).visit(parsed.program)
    const runtimeEdge = Object.entries(module.dependencies).find(
      ([id]) => !id.startsWith('\0') && id.endsWith('/jsx-runtime'),
    )
    const jsxSource = /@jsxImportSource\s+([^\s*]+)/
    const jsxComments = parsed.comments.filter(({ value }) => jsxSource.test(value))
    // an element with a key after a spread compiles to createElement from the import source
    // itself, so a module whose elements all do that records no jsx-runtime edge
    const importSource =
      runtimeEdge?.[0].slice(0, -'/jsx-runtime'.length) ??
      (hasJsx ? (jsxComments[0]?.value.match(jsxSource)?.[1] ?? 'react') : undefined)
    if (runtimeModule && importSource) {
      const runtime = jsxTarget(`${importSource}/jsx-runtime`)
      if (runtimeEdge && !runtime)
        throw new Error(`AoT JSX runtime missing: ${runtimeEdge[1]}`)
      const base = jsxTarget(importSource)
      jsxTargets[`${importSource}/jsx-runtime`] = runtime ?? ''
      jsxTargets[importSource] = base ?? ''
      if (!base && !runtime)
        throw new Error(`AoT JSX source missing: ${importSource} from ${module.id}`)
      const jsx = `jsx-${createHash('sha256').update(module.id).digest('hex')}`
      await mkdir(join(sources, jsx), { recursive: true })
      if (runtime)
        await writeSource(
          join(jsx, 'jsx-runtime.js'),
          `export * from ${JSON.stringify('../' + runtime)};`,
        )
      else await rm(join(sources, jsx, 'jsx-runtime.js'), { force: true })
      if (base)
        await writeSource(
          join(jsx, 'index.js'),
          `export * from ${JSON.stringify('../' + base)};`,
        )
      else await rm(join(sources, jsx, 'index.js'), { force: true })
      if (jsxComments.length) {
        for (const { start, end } of jsxComments)
          code.overwrite(
            start,
            end,
            rawContents.slice(start, end).replace(jsxSource, `@jsxImportSource ./${jsx}`),
          )
      } else {
        code.prepend(`/** @jsxImportSource ./${jsx} */\n`)
      }
    }
    if (file.endsWith('.d.ts')) {
      await writeSource(file, code.toString())
      emitted[file] = { key, map: '', files: written, jsx: jsxTargets }
      continue
    }
    const sourceMap = code.generateMap({
      source: module.sourcePath ?? module.id,
      includeContent: true,
      hires: true,
    })
    const map = composeSourceMaps(sourceMap.toString(), module.map)
    const locations = JSON.parse(map)
    delete locations.sourcesContent
    sourceMaps[file] = JSON.stringify(locations)
    await writeSource(
      file,
      code.toString() +
        '\n//# sourceMappingURL=data:application/json;base64,' +
        Buffer.from(map).toString('base64'),
    )
    emitted[file] = { key, map: sourceMaps[file], files: written, jsx: jsxTargets }
  }
  await writeFile(
    receipt + '.new',
    JSON.stringify({ modules: emitted, specifiers: specifierCache }),
  )
  await rename(receipt + '.new', receipt)
  await writeFile(
    join(output, 'tsconfig.json'),
    JSON.stringify({
      compilerOptions: {
        target: 'ESNext',
        // match the native babel preset: type-only fields must not shadow inherited methods.
        useDefineForClassFields: !reactNative,
        module: 'Preserve',
        moduleResolution: 'Bundler',
        jsx: 'react-jsx',
        allowImportingTsExtensions: true,
        allowJs: true,
        skipLibCheck: true,
        types: [],
        noCheck: true,
      },
    }),
  )
  const entry = files.get(graph.entry)
  if (!entry) throw new Error(`AoT entry missing: ${graph.entry}`)
  const entryFile = join(output, 'entry.ts')
  await writeFile(
    entryFile,
    [
      '// @ts-nocheck',
      ...graph.modules
        .filter(
          (module) =>
            (module.loader === 'ts' || module.loader === 'tsx') &&
            /declare\s+global\s*\{/.test(module.contents),
        )
        .map(
          (module) =>
            '/// <reference path="./node_modules/one-native-aot/' +
            files.get(module.id) +
            '" />',
        ),
    ].join('\n') +
      '\n' +
      (hostPrelude
        ? `require(${JSON.stringify('./node_modules/one-native-aot/' + files.get(hostPrelude.id))});\n`
        : '') +
      nativeAotPrelude +
      '\nrequire(' +
      JSON.stringify('./node_modules/one-native-aot/' + entry) +
      ');\n',
  )
  await writeFile(
    join(output, 'aot-sources.json'),
    JSON.stringify({ entry: graph.entry, modules: inventory }, null, 2),
  )
  await writeFile(join(output, 'aot-source-maps.json'), JSON.stringify(sourceMaps))
  return entryFile
}
