import { readFileSync } from 'node:fs'
import { relative } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { frameworkModule } from './frameworkFiles'
import { parseSync, Visitor, type ModuleExportName, type Program } from './oxc'
import { SourceEdits } from './sourceEdits'

export const LOADER_JSX_PREFIX = 'virtual:one-loader-jsx-'
export const CLIENT_PREFIX = LOADER_JSX_PREFIX + 'client:'
export const UNIVERSAL_ID = LOADER_JSX_PREFIX + 'universal'
// generated registrations import the helpers where they are defined, so they never
// load the whole platform entry that 'one' resolves to
export const LOADER_JSX_MODULE = frameworkModule('packages/one-v3/src/router/loaderJSX')

const USE_CLIENT_RE = /(['"])use client\1/

function hasUseClientDirective(program: Program): boolean {
  for (const node of program.body) {
    if (node.type !== 'ExpressionStatement' || !('directive' in node)) break
    if (node.directive === 'use client') return true
  }
  return false
}

type ClientExport = { local: string; exported: string }

function exportName(node: ModuleExportName) {
  return node.type === 'Literal' ? node.value : node.name
}

function collectClientExports(program: Program): ClientExport[] {
  const out: ClientExport[] = []
  for (const node of program.body) {
    if (node.type === 'ExportDefaultDeclaration') {
      const decl = node.declaration
      if (decl.type === 'Identifier') out.push({ local: decl.name, exported: 'default' })
      else if (
        (decl.type === 'FunctionDeclaration' || decl.type === 'ClassDeclaration') &&
        decl.id
      )
        out.push({ local: decl.id.name, exported: 'default' })
    } else if (node.type === 'ExportNamedDeclaration' && node.exportKind !== 'type') {
      const decl = node.declaration
      if (decl) {
        if (decl.type === 'VariableDeclaration') {
          for (const d of decl.declarations) {
            if (d.id.type === 'Identifier')
              out.push({ local: d.id.name, exported: d.id.name })
          }
        } else if (
          (decl.type === 'FunctionDeclaration' || decl.type === 'ClassDeclaration') &&
          decl.id
        ) {
          out.push({ local: decl.id.name, exported: decl.id.name })
        }
      } else if (!node.source) {
        for (const spec of node.specifiers) {
          if (spec.exportKind !== 'type' && spec.local.type !== 'Literal')
            out.push({ local: spec.local.name, exported: exportName(spec.exported) })
        }
      }
    }
  }
  return out.filter((e) => e.exported === 'default' || /^[A-Z]/.test(e.exported))
}

export function transformUseClient(code: string, id: string, root: string) {
  if (!USE_CLIENT_RE.test(code)) return
  const parsed = parseSync(id, code)
  if (parsed.errors.length || !hasUseClientDirective(parsed.program)) return
  const exports = collectClientExports(parsed.program)
  if (!exports.length) return

  const path = posixSeparators(relative(root, id))
  const s = new SourceEdits(code)
  const tags = exports
    .map(
      ({ local, exported }) =>
        `if ((typeof ${local} === 'function' || (typeof ${local} === 'object' && ${local} !== null)) && !${local}.__oneClientId) ${local}.__oneClientId = ${JSON.stringify(`${path}#${exported}`)}`,
    )
    .join('\n')
  const entries = exports.map(
    ({ local, exported }) => `${JSON.stringify(exported)}: ${local}`,
  )
  s.append(
    `\nimport { registerLoaderClientModule as __oneRegisterClient } from ${JSON.stringify(LOADER_JSX_MODULE)}\n${tags}\n__oneRegisterClient(${JSON.stringify(path)}, { ${entries.join(', ')} })\n`,
  )
  return { code: s.toString(), map: s.generateMap({ hires: true }) }
}

const packageUsesOne = new Map<string, boolean>()

function usesOnePackage(file: string) {
  const dir = /^(.*\/node_modules\/(?:@[^/]+\/)?[^/]+)\//.exec(file)?.[1]
  if (!dir) return false
  const cached = packageUsesOne.get(dir)
  if (cached !== undefined) return cached
  const pkg: {
    dependencies?: Record<string, string>
    peerDependencies?: Record<string, string>
  } = JSON.parse(readFileSync(`${dir}/package.json`, 'utf8'))
  const usesOne = Boolean(pkg.dependencies?.one || pkg.peerDependencies?.one)
  packageUsesOne.set(dir, usesOne)
  return usesOne
}

type LoaderJSXResolver = (
  source: string,
  importer: string,
) => Promise<{ id: string; external?: boolean | 'absolute' } | null | undefined>

export async function collectLoaderJSXRegistrationImports(
  program: Program,
  importer: string,
  resolve: LoaderJSXResolver,
): Promise<string[]> {
  let usesLink = false
  const clientImports: string[] = []
  const seen = new Set<string>()

  const visit = async (program: Program, importer: string): Promise<void> => {
    // a loader often reaches its renderer through `await import()`
    const sources: string[] = []
    const dynamic: string[] = []
    new Visitor({
      ImportExpression(node) {
        if (node.source.type === 'Literal' && typeof node.source.value === 'string')
          dynamic.push(node.source.value)
      },
    }).visit(program)
    for (const node of program.body) {
      if (
        (node.type !== 'ImportDeclaration' &&
          node.type !== 'ExportNamedDeclaration' &&
          node.type !== 'ExportAllDeclaration') ||
        !node.source ||
        ('importKind' in node && node.importKind === 'type') ||
        ('exportKind' in node && node.exportKind === 'type')
      )
        continue

      const source = node.source.value
      if (source === 'one') {
        if (
          node.type === 'ExportAllDeclaration' ||
          node.specifiers.some((specifier) => {
            if (specifier.type === 'ImportSpecifier')
              return (
                specifier.importKind !== 'type' &&
                exportName(specifier.imported) === 'Link'
              )
            if (specifier.type === 'ExportSpecifier')
              return (
                specifier.exportKind !== 'type' && exportName(specifier.local) === 'Link'
              )
            return true
          })
        )
          usesLink = true
        continue
      }
      sources.push(source)
    }
    for (const source of [...sources, ...dynamic]) {
      if (source === 'one' || source.startsWith('one/')) continue
      const resolved = await resolve(source, importer)
      if (!resolved || resolved.external) continue
      if (/node_modules/.test(resolved.id)) {
        usesLink ||= usesOnePackage(posixSeparators(resolved.id))
        continue
      }
      const file = resolved.id.split('?')[0]!
      const posixFile = posixSeparators(file)
      if (posixFile.includes('/packages/one-v3/')) continue
      if (seen.has(file)) continue
      seen.add(file)
      if (!/\.(js|jsx|ts|tsx)$/.test(file)) continue

      let sourceCode: string
      try {
        sourceCode = readFileSync(file, 'utf8')
      } catch {
        continue
      }
      const child = parseSync(file, sourceCode)
      if (child.errors.length) continue
      if (hasUseClientDirective(child.program)) {
        clientImports.push(`import ${JSON.stringify(CLIENT_PREFIX + file)}`)
      } else {
        await visit(child.program, file)
      }
    }
  }

  await visit(program, importer)
  return [...(usesLink ? [`import '${UNIVERSAL_ID}'`] : []), ...clientImports]
}
