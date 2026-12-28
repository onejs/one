import { existsSync, readFileSync } from 'node:fs'
import { platformSuffixes } from '@one/route-manifest'
import { dirname, isAbsolute, modulePath, resolve } from './hostPaths'
import { oxcErrorText, parseSync, type Node } from './oxc'
import { importedName, type SourceSyntax } from './sourceSyntax'
import type { SourceEdits } from './sourceEdits'
import type { BuildEnvironment, CompilerPlugin, ResolvedModule } from './types'

export const platformSpecifier = 'one/internal/platform'

type Platform = BuildEnvironment['platform']
type Export = { source: string; named?: string }

const SOURCE_EXTENSIONS = ['.tsx', '.ts', '.jsx', '.js', '.mjs', '.cjs']

function resolveRelativeModule(
  specifier: string,
  fromDir: string,
  platform?: Platform,
): string {
  const base = resolve(fromDir, specifier)
  if (!/\.[cm]?[jt]sx?$/.test(specifier)) {
    const extensions = [
      ...(platform
        ? platformSuffixes(platform).flatMap((suffix) =>
            ['tsx', 'ts', 'jsx', 'js'].map((ext) => `.${suffix}.${ext}`),
          )
        : []),
      ...SOURCE_EXTENSIONS,
    ]
    for (const ext of extensions) {
      const candidate = base + ext
      if (existsSync(candidate)) return candidate
    }
    for (const ext of extensions) {
      const candidate = resolve(base, `index${ext}`)
      if (existsSync(candidate)) return candidate
    }
  }
  return modulePath(Bun.resolveSync(specifier, fromDir))
}

const exportMaps = new Map<string, ReadonlyMap<string, Export>>()
const packageJsonPaths = new Map<string, string | null>()
const packageExportTargets = new Map<string, ReadonlyMap<string, string>>()
const pureBarrelFiles = new Map<string, boolean>()

function isPureReexportBarrel(path: string, platform?: Platform): boolean {
  const key = `${platform ?? ''}\0${path}`
  const cached = pureBarrelFiles.get(key)
  if (cached !== undefined) return cached
  if (!existsSync(path)) {
    pureBarrelFiles.set(key, false)
    return false
  }
  const { program, errors } = parseSync(path, readFileSync(path, 'utf8'))
  if (errors.length) {
    pureBarrelFiles.set(key, false)
    return false
  }
  let hasRuntimeReexport = false
  for (const declaration of program.body) {
    if (declaration.type === 'ImportDeclaration') {
      if (declaration.importKind === 'type') continue
      pureBarrelFiles.set(key, false)
      return false
    }
    if (declaration.type === 'ExportAllDeclaration') {
      if (declaration.exportKind === 'type') continue
      if (!declaration.source.value.startsWith('.')) {
        pureBarrelFiles.set(key, false)
        return false
      }
      hasRuntimeReexport = true
      continue
    }
    if (declaration.type === 'ExportNamedDeclaration') {
      if (declaration.exportKind === 'type') continue
      if (declaration.declaration || !declaration.source?.value.startsWith('.')) {
        pureBarrelFiles.set(key, false)
        return false
      }
      hasRuntimeReexport = true
      continue
    }
    pureBarrelFiles.set(key, false)
    return false
  }
  if (!hasRuntimeReexport) {
    pureBarrelFiles.set(key, false)
    return false
  }
  try {
    const mapped = exportsFrom(path, platform)
    const ok = mapped.size > 0
    pureBarrelFiles.set(key, ok)
    return ok
  } catch {
    pureBarrelFiles.set(key, false)
    return false
  }
}

function readPurePackageExports(pkgJsonPath: string): ReadonlyMap<string, string> {
  const cached = packageExportTargets.get(pkgJsonPath)
  if (cached) return cached
  const targets = new Map<string, string>()
  let raw: unknown
  try {
    raw = JSON.parse(readFileSync(pkgJsonPath, 'utf8'))
  } catch {
    packageExportTargets.set(pkgJsonPath, targets)
    return targets
  }
  if (raw && typeof raw === 'object' && !Array.isArray(raw)) {
    const sideEffects = 'sideEffects' in raw ? raw.sideEffects : undefined
    const jsPure =
      sideEffects === false ||
      (Array.isArray(sideEffects) &&
        sideEffects.every(
          (entry) =>
            typeof entry === 'string' && /\.(?:css|scss|sass|less|styl)$/.test(entry),
        ))
    const exportsField = 'exports' in raw ? raw.exports : undefined
    if (
      jsPure &&
      exportsField &&
      typeof exportsField === 'object' &&
      !Array.isArray(exportsField)
    ) {
      const pkgDir = dirname(pkgJsonPath)
      for (const [subpath, target] of Object.entries(exportsField)) {
        if (
          subpath.includes('*') ||
          typeof target !== 'string' ||
          !/\.[cm]?[jt]sx?$/.test(target)
        )
          continue
        targets.set(subpath, resolve(pkgDir, target))
      }
    }
  }
  packageExportTargets.set(pkgJsonPath, targets)
  return targets
}

function purePackageBarrel(
  specifier: string,
  importer: string,
  platform?: Platform,
): string | undefined {
  if (
    !specifier ||
    specifier[0] === '.' ||
    specifier[0] === '/' ||
    specifier[0] === '~' ||
    specifier.startsWith('node:') ||
    specifier === 'one' ||
    specifier.startsWith('one/') ||
    specifier === 'react' ||
    specifier.startsWith('react/') ||
    specifier === 'react-dom' ||
    specifier.startsWith('react-dom/') ||
    specifier === 'react-native' ||
    specifier.startsWith('react-native/')
  )
    return undefined
  const parts = specifier.split('/')
  const pkgName =
    specifier[0] === '@' ? `${parts[0]}/${parts[1] ?? ''}` : (parts[0] ?? '')
  if (!pkgName || (specifier[0] === '@' && parts.length < 2)) return undefined
  const rest = specifier.slice(pkgName.length)
  const subpath = rest ? `.${rest}` : '.'
  const importerDir = dirname(importer)
  const resolveKey = `${importerDir}\0${pkgName}`
  let pkgJsonPath = packageJsonPaths.get(resolveKey)
  if (pkgJsonPath === undefined) {
    try {
      pkgJsonPath = modulePath(Bun.resolveSync(`${pkgName}/package.json`, importerDir))
    } catch {
      pkgJsonPath = null
    }
    packageJsonPaths.set(resolveKey, pkgJsonPath)
  }
  if (!pkgJsonPath) return undefined
  const entryFile = readPurePackageExports(pkgJsonPath).get(subpath)
  if (!entryFile || !isPureReexportBarrel(entryFile, platform)) return undefined
  return entryFile
}

// each runtime export of a module mapped to the module that defines it, following
// relative export-star lines, so a specialized import never loads the whole entry
export function exportsFrom(
  path: string,
  platform?: Platform,
): ReadonlyMap<string, Export> {
  const key = `${platform ?? ''}\0${path}`
  const known = exportMaps.get(key)
  if (known) return known
  const exports = new Map<string, Export>()
  const starred = new Map<string, Export | null>()
  const imports = new Map<string, Export>()
  const code = readFileSync(path, 'utf8')
  const { program, errors } = parseSync(path, code)
  if (errors.length) throw new Error(oxcErrorText(code, errors))
  for (const declaration of program.body) {
    if (
      declaration.type !== 'ImportDeclaration' ||
      declaration.importKind === 'type' ||
      !declaration.source.value.startsWith('.')
    )
      continue
    const source = resolve(dirname(path), declaration.source.value)
    for (const item of declaration.specifiers) {
      if (item.type === 'ImportSpecifier' && item.importKind === 'type') continue
      const named =
        item.type === 'ImportSpecifier'
          ? importedName(item.imported)
          : item.type === 'ImportDefaultSpecifier'
            ? 'default'
            : undefined
      imports.set(item.local.name, { source, named })
    }
  }
  for (const declaration of program.body) {
    if (declaration.type === 'ExportAllDeclaration') {
      if (declaration.exportKind === 'type' || !declaration.source.value.startsWith('.'))
        continue
      if (!declaration.exported) {
        const file = resolveRelativeModule(
          declaration.source.value,
          dirname(path),
          platform,
        )
        for (const [name, part] of exportsFrom(file, platform)) {
          if (name === 'default') continue
          const seen = starred.get(name)
          // two star sources for one name export neither, as in ES modules
          starred.set(
            name,
            seen === undefined ||
              (seen && seen.source === part.source && seen.named === part.named)
              ? part
              : null,
          )
        }
        continue
      }
      const name = importedName(declaration.exported)
      if (name)
        exports.set(name, { source: resolve(dirname(path), declaration.source.value) })
      continue
    }
    if (
      declaration.type !== 'ExportNamedDeclaration' ||
      declaration.exportKind === 'type' ||
      (declaration.source && !declaration.source.value.startsWith('.'))
    )
      continue
    const declared = declaration.declaration
    if (
      declared?.type === 'FunctionDeclaration' ||
      declared?.type === 'ClassDeclaration'
    ) {
      if (declared.id)
        exports.set(declared.id.name, { source: path, named: declared.id.name })
      continue
    }
    if (declared?.type === 'VariableDeclaration') {
      for (const { id } of declared.declarations) {
        const names =
          id.type === 'Identifier'
            ? [id.name]
            : id.type === 'ObjectPattern'
              ? id.properties.flatMap((part) =>
                  part.type === 'Property' && part.value.type === 'Identifier'
                    ? [part.value.name]
                    : [],
                )
              : []
        for (const name of names) exports.set(name, { source: path, named: name })
      }
      continue
    }
    const source = declaration.source && resolve(dirname(path), declaration.source.value)
    for (const item of declaration.specifiers) {
      if (item.exportKind === 'type') continue
      const name = importedName(item.exported)
      const local = importedName(item.local)
      const binding = source ? { source, named: local } : local && imports.get(local)
      if (name && binding) exports.set(name, binding)
    }
  }
  for (const [name, part] of starred)
    if (part && !exports.has(name)) exports.set(name, part)
  exportMaps.set(key, exports)
  return exports
}

// `import { inferLanguageFromPath } from 'one/code'` imports each name from the module
// that defines it, so a helper never evaluates the rest of its entry, and
// `import * as UI from 'one/ui'` rewrites each static `UI.Sheet` read the same way
export function specializeSubpathImports(
  syntax: SourceSyntax,
  edit: () => SourceEdits,
  entry: (specifier: string) => string | undefined,
  platform?: Platform,
) {
  let reads: ReturnType<typeof memberReads> | undefined
  for (const node of syntax.imports) {
    if (node.importKind === 'type' || !node.specifiers.length) continue
    const file = entry(node.source.value)
    if (!file) continue
    const exports = exportsFrom(file, platform)
    const namespace = node.specifiers.length === 1 ? node.specifiers[0] : undefined
    if (namespace?.type === 'ImportNamespaceSpecifier') {
      reads ??= memberReads(syntax, edit)
      const binding = syntax.binding(node, namespace.local.name)
      if (!binding || binding.written) continue
      const members: Members = new Map(exports)
      let kept = false
      let typed = false
      for (const reference of binding.references) {
        if (syntax.typeOnly.has(reference)) {
          typed = true
          continue
        }
        const read = reads.outer(reference)
        const member = syntax.parent(read)
        if (
          !member ||
          !('object' in member) ||
          member.object !== read ||
          !reads.rewriteMember(member, members)
        )
          kept = true
      }
      if (!kept) {
        if (typed) edit().prependLeft(node.start + 'import'.length, ' type')
        else edit().remove(node.start, node.end)
      }
      continue
    }
    const moved: string[] = []
    const types: string[] = []
    let dropped = 0
    for (const specifier of node.specifiers) {
      if (specifier.type !== 'ImportSpecifier') break
      const imported = importedName(specifier.imported)
      if (!imported) break
      const local = specifier.local.name
      const name = (from: string) => (from === local ? local : from + ' as ' + local)
      if (specifier.importKind === 'type') {
        types.push(name(imported))
        continue
      }
      const part = exports.get(imported)
      if (!part) break
      const members = part.named
        ? namespaceMembers(file, part.named, platform)
        : undefined
      const binding = members && syntax.binding(node, local)
      if (binding && !binding.written) {
        reads ??= memberReads(syntax, edit)
        let kept = false
        let typed = false
        for (const reference of binding.references) {
          if (syntax.typeOnly.has(reference)) {
            typed = true
            continue
          }
          const read = reads.outer(reference)
          const member = syntax.parent(read)
          if (
            !member ||
            !('object' in member) ||
            member.object !== read ||
            !reads.rewriteMember(member, members)
          )
            kept = true
        }
        if (!kept) {
          if (typed) types.push(name(imported))
          else dropped++
          continue
        }
      }
      moved.push(
        'import ' +
          (part.named ? '{ ' + name(part.named) + ' }' : '* as ' + local) +
          ' from ' +
          JSON.stringify(part.source) +
          ';',
      )
    }
    if (moved.length + types.length + dropped !== node.specifiers.length) continue
    if (types.length)
      moved.push(
        'import type { ' +
          types.join(', ') +
          ' } from ' +
          JSON.stringify(node.source.value) +
          ';',
      )
    edit().overwrite(node.start, node.end, moved.join(' '))
  }
}

// a namespace object's members: each leaf names the module that defines it, and
// a nested namespace (one/ios) maps its own members the same way
type Members = Map<string, Export | Members>
const memberMaps = new Map<string, Members | undefined>()

function frozenObject(node: Node | null | undefined): Node | undefined {
  if (node?.type === 'ObjectExpression') return node
  if (node?.type === 'ParenthesizedExpression') return frozenObject(node.expression)
  // `(() => Object.freeze({ ... }))()`, the form that keeps a pure annotation
  const callee =
    node?.type === 'CallExpression' && !node.arguments.length
      ? node.callee.type === 'ParenthesizedExpression'
        ? node.callee.expression
        : node.callee
      : undefined
  if (
    callee?.type === 'ArrowFunctionExpression' &&
    callee.expression &&
    !callee.params.length
  )
    return frozenObject(callee.body)
  if (
    node?.type === 'CallExpression' &&
    node.callee.type === 'MemberExpression' &&
    node.callee.object.type === 'Identifier' &&
    node.callee.object.name === 'Object' &&
    memberName(node.callee) === 'freeze' &&
    node.arguments.length === 1
  )
    return frozenObject(node.arguments[0])
}

// the members of `export const <name> = Object.freeze({ ... })` in a module. a
// property this cannot trace to an import or to an export of the module stays on
// the full import, and a spread it cannot follow leaves the whole object unmapped,
// so a rewrite never points a read at the wrong module.
function namespaceMembers(
  path: string,
  name: string,
  platform?: Platform,
): Members | undefined {
  const key = `${platform ?? ''}\0${path}#${name}`
  if (memberMaps.has(key)) return memberMaps.get(key)
  memberMaps.set(key, undefined)
  const { program, module, errors } = parseSync(path, readFileSync(path, 'utf8'))
  if (errors.length) return undefined
  // packed modules export the minified binding separately, e.g. export { x as One }
  const local = module.staticExports
    .flatMap(({ entries }) => entries)
    .find(
      (entry) => !entry.isType && !entry.moduleRequest && entry.exportName.name === name,
    )?.localName.name
  if (!local) return undefined
  const imports = new Map<string, { file: string; export: Export }>()
  const namespaces = new Map<string, string>()
  for (const declaration of program.body) {
    if (
      declaration.type !== 'ImportDeclaration' ||
      declaration.importKind === 'type' ||
      !declaration.source.value.startsWith('.')
    )
      continue
    const specifier = declaration.source.value
    for (const item of declaration.specifiers) {
      if (item.type === 'ImportNamespaceSpecifier') {
        namespaces.set(item.local.name, specifier)
        continue
      }
      if (item.type !== 'ImportSpecifier' || item.importKind === 'type') continue
      const named = importedName(item.imported)
      if (!named) continue
      imports.set(item.local.name, {
        file: resolveRelativeModule(specifier, dirname(path), platform),
        export: { source: resolve(dirname(path), specifier), named },
      })
    }
  }
  const localExport = (name: string) => {
    const part = exportsFrom(path, platform).get(name)
    return part?.source === path && part.named === name ? part : undefined
  }
  const objectMembers = (object: Node): Members | undefined => {
    if (object.type !== 'ObjectExpression') return undefined
    const members = new Map<string, Export | Members>()
    for (const property of object.properties) {
      if (property.type === 'SpreadElement') {
        if (property.argument.type !== 'Identifier') return undefined
        const name = property.argument.name
        const namespace = namespaces.get(name)
        const spread = imports.get(name)
        const nested = namespace
          ? exportsFrom(
              resolveRelativeModule(namespace, dirname(path), platform),
              platform,
            )
          : spread?.export.named &&
            namespaceMembers(spread.file, spread.export.named, platform)
        if (!nested) return undefined
        // untracked exports can shadow properties earlier in the object
        if (namespace) members.clear()
        for (const [member, part] of nested) members.set(member, part)
        continue
      }
      const member = property.computed ? undefined : importedName(property.key)
      if (!member) return undefined
      const value = property.value
      const nested = frozenObject(value)
      const part = nested
        ? objectMembers(nested)
        : value.type === 'Identifier'
          ? (imports.get(value.name)?.export ??
            namespaceMembers(path, value.name, platform) ??
            localExport(value.name))
          : undefined
      if (part) members.set(member, part)
      else members.delete(member)
    }
    return members
  }
  for (const node of program.body) {
    const declaration = node.type === 'ExportNamedDeclaration' ? node.declaration : node
    if (declaration?.type !== 'VariableDeclaration') continue
    for (const declarator of declaration.declarations) {
      if (declarator.id.type !== 'Identifier' || declarator.id.name !== local) continue
      const object = frozenObject(declarator.init)
      const members = object && objectMembers(object)
      memberMaps.set(key, members)
      return members
    }
  }
  return undefined
}

function memberName(node: Node) {
  if (node.type === 'JSXMemberExpression') return node.property.name
  if (node.type === 'MemberExpression') {
    if (!node.computed && node.property.type === 'Identifier') return node.property.name
    if (
      node.computed &&
      node.property.type === 'Literal' &&
      typeof node.property.value === 'string'
    )
      return node.property.value
  }
}

// rewrites a static read of a namespace member (One.Haptics, iOS.Sheet,
// Scene.ModelViewer) to its defining module; reports whether it did
function memberReads(syntax: SourceSyntax, edit: () => SourceEdits) {
  const memberImports = new Map<string, string>()
  const ensureMemberImport = (memberName: string, part: Export) => {
    const key = part.source + '#' + part.named
    let local = memberImports.get(key)
    if (!local) {
      local = syntax.uid(memberName)
      memberImports.set(key, local)
      const bindings = part.named ? `{ ${part.named} as ${local} }` : `* as ${local}`
      edit().append(`\nimport ${bindings} from ${JSON.stringify(part.source)};`)
    }
    return local
  }
  // parentheses and type assertions leave a read the same read: `(One as T).Motion`
  const outer = (node: Node) => {
    let read = node
    for (
      let parent = syntax.parent(read);
      (parent?.type === 'ParenthesizedExpression' ||
        parent?.type === 'TSAsExpression' ||
        parent?.type === 'TSSatisfiesExpression' ||
        parent?.type === 'TSNonNullExpression' ||
        parent?.type === 'TSTypeAssertion') &&
      parent.expression === read;
      parent = syntax.parent(read)
    )
      read = parent
    return read
  }
  const collectMemberReads = (
    read: Node,
    members: Members | undefined,
    changes: (() => void)[],
  ): boolean => {
    const name = memberName(read)
    if (!name || Object.hasOwn(Object.prototype, name)) return false
    const part = members?.get(name)
    if (!part) return false
    if (part instanceof Map) {
      const target = outer(read)
      const inner = syntax.parent(target)
      if (inner && 'object' in inner && inner.object === target)
        return collectMemberReads(inner, part, changes)
      if (
        inner?.type !== 'VariableDeclarator' ||
        inner.init !== target ||
        inner.id.type !== 'Identifier'
      )
        return false
      const declaration = syntax.parent(inner)
      if (
        declaration?.type !== 'VariableDeclaration' ||
        declaration.kind !== 'const' ||
        declaration.declarations.length !== 1 ||
        syntax.parent(declaration)?.type === 'ExportNamedDeclaration'
      )
        return false
      const binding = syntax.binding(inner, inner.id.name)
      if (!binding || binding.written) return false
      for (const reference of binding.references) {
        const alias = outer(reference)
        const member = syntax.parent(alias)
        if (
          syntax.typeOnly.has(reference) ||
          !member ||
          !('object' in member) ||
          member.object !== alias ||
          !collectMemberReads(member, part, changes)
        )
          return false
      }
      changes.push(() => edit().remove(declaration.start, declaration.end))
      return true
    }
    if (syntax.writes.has(read)) return false
    changes.push(() =>
      edit().overwrite(read.start, read.end, ensureMemberImport(name, part)),
    )
    return true
  }
  const rewriteMember = (read: Node, members: Members | undefined) => {
    const changes: (() => void)[] = []
    if (!collectMemberReads(read, members, changes)) return false
    for (const change of changes) change()
    return true
  }
  return { outer, rewriteMember }
}

export function specializeOne(
  syntax: SourceSyntax,
  edit: SourceEdits,
  direct?: ReadonlyMap<string, Export>,
  movedSources?: ReadonlySet<number>,
  platform?: string,
  oneSource = direct?.get('One'),
) {
  const oneMembers =
    oneSource?.named && isAbsolute(oneSource.source)
      ? namespaceMembers(
          modulePath(Bun.resolveSync(oneSource.source, '/')),
          oneSource.named,
        )
      : undefined
  const { outer, rewriteMember } = memberReads(syntax, () => edit)
  for (const node of syntax.imports) {
    if (
      node.source.value !== 'one' ||
      node.importKind === 'type' ||
      !node.specifiers.length ||
      movedSources?.has(node.source.start)
    )
      continue
    let full = false
    const unread = new Set<Node>()
    const typed = new Set<Node>()
    for (const specifier of node.specifiers) {
      if (specifier.type !== 'ImportSpecifier') {
        full = true
        continue
      }
      if (specifier.importKind === 'type') continue
      const name = importedName(specifier.imported)
      const nested = name && name !== 'One' ? oneMembers?.get(name) : undefined
      if (name !== 'One' && !(nested instanceof Map)) continue
      const members = nested instanceof Map ? nested : oneMembers
      const binding = syntax.binding(node, specifier.local.name)
      if (!binding || (binding.written && name !== 'One')) continue
      if (binding.written) full = true
      let reads = 0
      for (const reference of binding.references) {
        if (syntax.typeOnly.has(reference)) {
          typed.add(specifier)
          continue
        }
        reads++
        const read = outer(reference)
        const member = syntax.parent(read)
        if (!member || !('object' in member) || member.object !== read) {
          if (name === 'One') full = true
          continue
        }
        const memberKey = memberName(member)
        const comparison = syntax.parent(member)
        if (
          name === 'One' &&
          memberKey === 'platform' &&
          platform &&
          !binding.written &&
          comparison?.type === 'BinaryExpression' &&
          (comparison.operator === '===' || comparison.operator === '!==')
        ) {
          edit.overwrite(member.start, member.end, JSON.stringify(platform))
          reads--
          continue
        }
        if (!memberKey || Object.hasOwn(Object.prototype, memberKey)) {
          if (name === 'One') full = true
        } else if (rewriteMember(member, members)) reads--
      }
      if (!reads) unread.add(specifier)
    }
    if (full) continue
    const kept: string[] = []
    const types: string[] = []
    const moved: string[] = []
    for (const specifier of node.specifiers) {
      if (specifier.type !== 'ImportSpecifier') continue
      const imported =
        specifier.imported.type === 'Identifier'
          ? specifier.imported.name
          : JSON.stringify(specifier.imported.value)
      const local = specifier.local.name
      const name = (from: string) => (from === local ? local : from + ' as ' + local)
      const part = direct?.get(imported)
      if (unread.has(specifier)) {
        if (typed.has(specifier)) types.push(name(imported))
      } else if (specifier.importKind === 'type') types.push(name(imported))
      else if (!part) kept.push(name(imported))
      else
        moved.push(
          'import ' +
            (part.named ? '{ ' + name(part.named) + ' }' : '* as ' + local) +
            ' from ' +
            JSON.stringify(part.source) +
            ';',
        )
    }
    if (!moved.length && !unread.size) {
      edit.overwrite(
        node.source.start,
        node.source.end,
        JSON.stringify(platformSpecifier),
      )
      continue
    }
    const from = JSON.stringify(platformSpecifier)
    edit.overwrite(
      node.start,
      node.end,
      [
        ...(kept.length ? ['import { ' + kept.join(', ') + ' } from ' + from + ';'] : []),
        ...(types.length
          ? ['import type { ' + types.join(', ') + ' } from ' + from + ';']
          : []),
        ...moved,
      ].join(' '),
    )
  }
  // `export { Link } from 'one'` re-exports from the defining module the same way
  for (const node of syntax.program.body) {
    if (
      node.type !== 'ExportNamedDeclaration' ||
      node.source?.value !== 'one' ||
      node.exportKind === 'type' ||
      !node.specifiers.length
    )
      continue
    const types: string[] = []
    const moved: string[] = []
    for (const specifier of node.specifiers) {
      const local = importedName(specifier.local)
      const exported = importedName(specifier.exported)
      if (!local || !exported) break
      const name = local === exported ? local : local + ' as ' + exported
      if (specifier.exportKind === 'type') {
        types.push(name)
        continue
      }
      const part = direct?.get(local)
      if (!part) break
      moved.push(
        (part.named
          ? 'export { ' +
            (part.named === exported ? exported : part.named + ' as ' + exported) +
            ' }'
          : 'export * as ' + exported) +
          ' from ' +
          JSON.stringify(part.source) +
          ';',
      )
    }
    if (types.length + moved.length !== node.specifiers.length) continue
    edit.overwrite(
      node.start,
      node.end,
      [
        ...(types.length ? ['export type { ' + types.join(', ') + " } from 'one';"] : []),
        ...moved,
      ].join(' '),
    )
  }
}

// resolves `one` to the platform entry and, when specializing, points each static
// One member read and each subpath import at its defining module. `subpaths`
// names the files the platform's subpath imports resolve to.
export function oneUI(
  platform: ResolvedModule,
  specialize: boolean,
  subpaths: Readonly<Record<string, string>> = {},
): CompilerPlugin {
  const directByPlatform = new Map<Platform, ReadonlyMap<string, Export>>()
  return {
    name: 'one:ui',
    resolve(specifier) {
      if (specifier === 'one' || specifier === platformSpecifier) return platform
    },
    syntax: specialize
      ? {
          filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
          run(source, file, environment, kind, syntax, edit) {
            if (kind !== 'file') return
            if (
              platform.kind === 'file' &&
              /\bfrom\s*['"](?!\.|\/|~|node:|(?:react|react-dom|react-native)(?:\/|['"]))/.test(
                source,
              )
            )
              specializeSubpathImports(
                syntax(),
                edit,
                (specifier) =>
                  specifier.startsWith('one/') && Object.hasOwn(subpaths, specifier)
                    ? subpaths[specifier]
                    : purePackageBarrel(specifier, file, environment.platform),
                environment.platform,
              )
            if (!/\bfrom\s*['"]one['"]/.test(source)) return
            // names the entry itself declares stay on the platform specifier
            let direct: ReadonlyMap<string, Export> | undefined
            if (platform.kind === 'file') {
              direct = directByPlatform.get(environment.platform)
              if (!direct) {
                direct = new Map(
                  [...exportsFrom(platform.path, environment.platform)].filter(
                    ([, part]) => part.source !== platform.path,
                  ),
                )
                directByPlatform.set(environment.platform, direct)
              }
            }
            specializeOne(syntax(), edit(), direct)
          },
        }
      : undefined,
  }
}
