// ported from One 2, packages/one/src/typed-routes
import { readFileSync, statSync } from 'node:fs'
import { dirname, join, resolve } from '@one/host-paths/path'
import {
  parseSync,
  Visitor,
  type Argument,
  type Expression,
  type ModuleExportName,
} from './oxc'
import { createPathsMatcher, getTsconfig } from './tsconfigPaths'

type SearchSchemaRef = {
  module: string
  isFile: boolean
  name: string

  local?: string
}

type SearchSchemaUse =
  | { kind: 'local'; name: string; line: number }
  | { kind: 'import'; source: string; name: string; line: number }
  | { kind: 'unassociated'; line: number }

type ModuleInfo = {
  imports: string[]
  uses: SearchSchemaUse[]

  exportedLocals: Map<string, string>
  exportsLoader: boolean
}

export type SearchSchemaScan = {
  schemas: SearchSchemaRef[]

  files: Set<string>
  unassociated: { file: string; line: number }[]
}

const extensions = ['.tsx', '.ts', '.jsx', '.js', '.mjs']

const moduleCache = new Map<string, { stamp: string; info: ModuleInfo }>()

function exportName(name: ModuleExportName) {
  return name.type === 'Literal' ? name.value : name.name
}

function lineOf(code: string, offset: number) {
  let line = 1
  for (let i = 0; i < offset; i++) if (code.charCodeAt(i) === 10) line++
  return line
}

function readModule(file: string): ModuleInfo | undefined {
  let stat
  try {
    stat = statSync(file)
  } catch {
    return undefined
  }

  if (!stat.isFile()) return undefined
  const stamp = `${stat.mtimeMs}:${stat.size}`
  const cached = moduleCache.get(file)
  if (cached?.stamp === stamp) return cached.info

  const code = readFileSync(file, 'utf8')
  const info = analyzeModule(file, code)
  moduleCache.set(file, { stamp, info })
  return info
}

function analyzeModule(file: string, code: string): ModuleInfo {
  const info: ModuleInfo = {
    imports: [],
    uses: [],
    exportedLocals: new Map(),
    exportsLoader: false,
  }

  const result = parseSync(file, code)
  if (result.errors.length) return info

  const importedNames = new Map<string, { source: string; name: string }>()
  const namespaces = new Map<string, string>()
  const hookNames = new Set<string>()
  const oneNamespaces = new Set<string>()
  const topLevelNames = new Set<string>()

  for (const node of result.program.body) {
    switch (node.type) {
      case 'ImportDeclaration': {
        const source = node.source.value
        if (node.importKind === 'type') break
        if (source === 'one') {
          for (const spec of node.specifiers) {
            if (
              spec.type === 'ImportSpecifier' &&
              exportName(spec.imported) === 'useSearchParams'
            )
              hookNames.add(spec.local.name)
            if (spec.type === 'ImportNamespaceSpecifier')
              oneNamespaces.add(spec.local.name)
          }
          break
        }
        info.imports.push(source)
        for (const spec of node.specifiers) {
          if (spec.type === 'ImportSpecifier' && spec.importKind === 'type') continue
          if (spec.type === 'ImportNamespaceSpecifier') {
            namespaces.set(spec.local.name, source)
          } else {
            importedNames.set(spec.local.name, {
              source,
              name:
                spec.type === 'ImportDefaultSpecifier'
                  ? 'default'
                  : exportName(spec.imported),
            })
          }
        }
        break
      }
      case 'ExportAllDeclaration':
        if (node.exportKind !== 'type') info.imports.push(node.source.value)
        break
      case 'ExportNamedDeclaration': {
        if (node.exportKind === 'type') break
        if (node.source) info.imports.push(node.source.value)
        for (const spec of node.specifiers) {
          if (spec.exportKind === 'type') continue
          const name = exportName(spec.exported)
          if (!node.source) info.exportedLocals.set(exportName(spec.local), name)
          if (name === 'loader') info.exportsLoader = true
        }
        const declaration = node.declaration
        if (
          declaration?.type === 'FunctionDeclaration' &&
          declaration.id?.name === 'loader'
        )
          info.exportsLoader = true
        for (const declarator of declaration?.type === 'VariableDeclaration'
          ? declaration.declarations
          : []) {
          if (declarator.id.type === 'Identifier') {
            if (declarator.id.name === 'loader') info.exportsLoader = true
            info.exportedLocals.set(declarator.id.name, declarator.id.name)
            topLevelNames.add(declarator.id.name)
          }
        }
        break
      }
      case 'VariableDeclaration':
        for (const declarator of node.declarations) {
          if (declarator.id.type === 'Identifier') topLevelNames.add(declarator.id.name)
        }
        break
    }
  }

  if (!hookNames.size && !oneNamespaces.size) return info

  const isHook = (callee: Expression) =>
    (callee.type === 'Identifier' && hookNames.has(callee.name)) ||
    (callee.type === 'MemberExpression' &&
      !callee.computed &&
      callee.property.type === 'Identifier' &&
      callee.object.type === 'Identifier' &&
      oneNamespaces.has(callee.object.name) &&
      callee.property.name === 'useSearchParams')

  const traceSchemaArgument = (
    arg: Argument | undefined,
  ): SearchSchemaUse | undefined => {
    if (!arg || arg.type === 'ObjectExpression') return undefined
    const line = lineOf(code, arg.start)
    if (arg.type === 'Identifier') {
      const imported = importedNames.get(arg.name)
      if (imported) return { kind: 'import', ...imported, line }
      if (topLevelNames.has(arg.name)) return { kind: 'local', name: arg.name, line }
    }
    if (
      arg.type === 'MemberExpression' &&
      !arg.computed &&
      arg.property.type === 'Identifier' &&
      arg.object.type === 'Identifier' &&
      namespaces.has(arg.object.name)
    ) {
      return {
        kind: 'import',
        source: namespaces.get(arg.object.name)!,
        name: arg.property.name,
        line,
      }
    }
    return { kind: 'unassociated', line }
  }

  new Visitor({
    CallExpression(node) {
      if (!isHook(node.callee)) return
      const use = traceSchemaArgument(node.arguments[0])
      if (use) info.uses.push(use)
    },
  }).visit(result.program)
  return info
}

function resolveFile(base: string): string | undefined {
  const candidates = [
    base,
    ...extensions.map((ext) => base + ext),
    ...extensions.map((ext) => join(base, `index${ext}`)),

    ...(/\.[cm]?js$/.test(base)
      ? extensions.map((ext) => base.replace(/\.[cm]?js$/, ext))
      : []),
  ]
  return candidates.find((candidate) => {
    try {
      return statSync(candidate).isFile()
    } catch {
      return false
    }
  })
}

function createResolver(root: string) {
  const config = getTsconfig(root)
  const match = config && createPathsMatcher(config)
  return (specifier: string, from: string) => {
    if (specifier.startsWith('.')) return resolveFile(resolve(dirname(from), specifier))
    for (const candidate of match?.(specifier) ?? []) {
      const file = resolveFile(candidate)
      if (file) return file
    }
  }
}

export function createSearchSchemaScanner(root: string) {
  const resolveUncached = createResolver(root)

  const infos = new Map<string, ModuleInfo | undefined>()
  const resolved = new Map<string, string | undefined>()

  const resolveSpecifier = (specifier: string, from: string) => {
    const key = `${from}\0${specifier}`
    if (!resolved.has(key)) resolved.set(key, resolveUncached(specifier, from))
    return resolved.get(key)
  }

  const getModule = (file: string) => {
    if (!infos.has(file)) infos.set(file, readModule(file))
    return infos.get(file)
  }

  const exportsLoader = (file: string) => getModule(file)?.exportsLoader ?? false

  function scan(entries: string[]): SearchSchemaScan {
    const files = new Set<string>()
    const schemas = new Map<string, SearchSchemaRef>()
    const unassociated: SearchSchemaScan['unassociated'] = []
    const queue = [...entries]

    while (queue.length) {
      const file = queue.pop()!
      if (files.has(file)) continue
      files.add(file)
      const info = getModule(file)
      if (!info) continue

      for (const specifier of info.imports) {
        const target = resolveSpecifier(specifier, file)
        if (target) queue.push(target)
      }

      for (const use of info.uses) {
        if (use.kind === 'unassociated') {
          unassociated.push({ file, line: use.line })
        } else if (use.kind === 'local') {
          const name = info.exportedLocals.get(use.name)
          if (name)
            schemas.set(`${file}\0${name}`, {
              module: file,
              isFile: true,
              name,
              local: use.name,
            })
          else unassociated.push({ file, line: use.line })
        } else {
          const target = resolveSpecifier(use.source, file)
          if (target) {
            schemas.set(`${target}\0${use.name}`, {
              module: target,
              isFile: true,
              name: use.name,
            })
          } else if (use.source.startsWith('.')) {
            unassociated.push({ file, line: use.line })
          } else {
            schemas.set(`${use.source}\0${use.name}`, {
              module: use.source,
              isFile: false,
              name: use.name,
            })
          }
        }
      }
    }

    const sorted = [...schemas.values()].sort((a, b) =>
      a.module === b.module ? (a.name < b.name ? -1 : 1) : a.module < b.module ? -1 : 1,
    )
    return { schemas: sorted, files, unassociated }
  }

  return { scan, exportsLoader }
}
