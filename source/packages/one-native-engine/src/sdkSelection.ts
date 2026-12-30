import { existsSync, readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { dirname, modulePath, resolve } from '@one/bundler/host-paths'
import {
  parseSync,
  Visitor,
  visitorKeys,
  type ArrowFunctionExpression,
  type Function as OxcFunction,
  type Node,
  type Program,
} from '@one/bundler/oxc'
import { macSdkFacadeId, sdkFacades } from '../../one-v3/native/apple/sdk/facades'
import type { NativeAotGraph, NativeAotModule } from '@one/native-engine/types'

const sdkTypesDir = modulePath(
  fileURLToPath(new URL('../../one-v3/native/apple/sdk/', import.meta.url)),
)

const primitiveTypeLeaves = new Set([
  'string',
  'number',
  'boolean',
  'void',
  'null',
  'undefined',
  'bigint',
  'ArrayBuffer',
  'Date',
  'globalThis.Date',
])

function isPrimitiveTsReturn(
  raw: string,
  aliases: ReadonlySet<string> = primitiveTypeLeaves,
): boolean {
  let text = raw.trim()
  while (text.startsWith('(') && text.endsWith(')')) {
    let depth = 0
    let wrapsWhole = true
    for (let i = 0; i < text.length - 1; i++) {
      if (text[i] === '(') depth++
      else if (text[i] === ')') {
        depth--
        if (depth === 0) {
          wrapsWhole = false
          break
        }
      }
    }
    if (!wrapsWhole) break
    text = text.slice(1, -1).trim()
  }
  if (text.startsWith('Promise<') && text.endsWith('>'))
    return isPrimitiveTsReturn(text.slice('Promise<'.length, -1), aliases)
  // split top-level union `A | B`
  const parts: string[] = []
  let depth = 0
  let start = 0
  for (let i = 0; i < text.length; i++) {
    const ch = text[i]
    if (ch === '(' || ch === '<' || ch === '{' || ch === '[') depth++
    else if (ch === ')' || ch === '>' || ch === '}' || ch === ']') depth--
    else if (ch === '|' && depth === 0) {
      parts.push(text.slice(start, i).trim())
      start = i + 1
    }
  }
  if (parts.length > 0) {
    parts.push(text.slice(start).trim())
    return parts.every((part) => isPrimitiveTsReturn(part, aliases))
  }
  if (primitiveTypeLeaves.has(text) || aliases.has(text) || text === 'string & {}')
    return true
  if (/^"(?:[^"\\]|\\.)*"$/.test(text) || /^'(?:[^'\\]|\\.)*'$/.test(text)) return true
  if (/^-?\d+(?:\.\d+)?$/.test(text)) return true
  return false
}

const frameworkMemberReturnKinds = new Map<
  string,
  { primitive: Set<string>; nonPrimitive: Set<string>; staticPrimitive: Set<string> }
>()

function frameworkReturnKinds(dtsPath: string) {
  const cached = frameworkMemberReturnKinds.get(dtsPath)
  if (cached) return cached
  const primitive = new Set<string>()
  const nonPrimitive = new Set<string>()
  const staticPrimitive = new Set<string>()
  if (existsSync(dtsPath)) {
    const text = readFileSync(dtsPath, 'utf8')
    const aliases = new Set<string>()
    for (const [, name, type] of text.matchAll(
      /^export type ([A-Za-z_$][\w$]*) = (.+);$/gm,
    )) {
      if (isPrimitiveTsReturn(type!)) aliases.add(name!)
    }
    const memberLine =
      /^ {4}(?:(get|set)\s+|readonly\s+)?([A-Za-z_$][\w$]*)(\([^)]*\))?:\s*(.+);$/gm
    for (const match of text.matchAll(memberLine)) {
      const kind = match[1]
      const name = match[2]!
      const ret = match[4]!
      if (name === 'static' || name === 'declare' || name === 'constructor') continue
      if (kind === 'set' || isPrimitiveTsReturn(ret, aliases)) primitive.add(name)
      else nonPrimitive.add(name)
    }
    const staticMemberLine =
      /^ {4}static\s+(?:(get)\s+|readonly\s+)?([A-Za-z_$][\w$]*)(\([^\r\n]*?\))?:\s*(.+);$/gm
    for (const [, owner, body] of text.matchAll(
      /^export declare class ([\w$]+)[^\r\n]*\{\r?\n([\s\S]*?)^}/gm,
    )) {
      const nonPrimitiveStatic = new Set<string>()
      for (const [, , name, , ret] of body!.matchAll(staticMemberLine)) {
        const key = `${owner}.${name}`
        if (isPrimitiveTsReturn(ret!, aliases)) staticPrimitive.add(key)
        else nonPrimitiveStatic.add(key)
      }
      for (const key of nonPrimitiveStatic) staticPrimitive.delete(key)
    }
  }
  const result = { primitive, nonPrimitive, staticPrimitive }
  frameworkMemberReturnKinds.set(dtsPath, result)
  return result
}

function computePrimitiveInstanceMembers(declarations: Iterable<string>): Set<string> {
  const allPrimitive = new Set<string>()
  const anyNonPrimitive = new Set<string>()
  for (const path of declarations) {
    const { primitive, nonPrimitive } = frameworkReturnKinds(path)
    for (const name of primitive) allPrimitive.add(name)
    for (const name of nonPrimitive) anyNonPrimitive.add(name)
  }
  const safe = new Set<string>()
  for (const name of allPrimitive) {
    if (!anyNonPrimitive.has(name)) safe.add(name)
  }
  return safe
}

// keep path-identity lookups off static `new URL(...)` literals so check-commit
// import graphs do not pull all of packages/one-v3/src into native build checks.
const oneV3SrcDir = resolve(dirname(fileURLToPath(import.meta.url)), '../../one-v3/src')
const oneV3SrcRoot = oneV3SrcDir + '/'
const sdkRuntimeFiles = new Set(
  [
    'platform/sdk/iosRuntime.native.ts',
    'platform/sdk/iosRuntime.ui.ios.ts',
    'platform/sdk/index.ts',
    'platform/sdk/wire.ts',
    'platform/sdk/react.ts',
  ].map((file) => resolve(oneV3SrcDir, file)),
)
const nativeHandleFile = resolve(oneV3SrcDir, 'platform/nativeHandle.ios.ts')
const uikitContentModule = resolve(oneV3SrcDir, 'platform/UIKitContent.native.tsx')
const iosNamespaceModule = resolve(oneV3SrcDir, 'platform/iosNamespace.ts')

const sdkSafeRuntimeImports = new Set([
  'SDKHandle',
  'borrowSDKHandle',
  'callSDKMethodAsync',
  'observeSDKProperty',
  'useSDKProperty',
  'useSDKSequence',
  'subscribeSDK',
  'registerSDKClass',
  'registerSDKProtocol',
])

const safeGlobalCalls = new Set([
  'Boolean',
  'Number',
  'String',
  'BigInt',
  'Symbol',
  'parseInt',
  'parseFloat',
  'isNaN',
  'isFinite',
  'encodeURIComponent',
  'decodeURIComponent',
  'encodeURI',
  'decodeURI',
  'Error',
  'TypeError',
  'RangeError',
  'SyntaxError',
  'Date',
  'DOMException',
  'Blob',
  'Uint8Array',
  'Int8Array',
  'Uint16Array',
  'Int16Array',
  'Uint32Array',
  'Int32Array',
  'Float32Array',
  'Float64Array',
  'DataView',
  'ArrayBuffer',
  'URL',
  'URLSearchParams',
])

const safeObjectMethods = new Set([
  'is',
  'hasOwn',
  'keys',
  'values',
  'entries',
  'fromEntries',
  'freeze',
])
const safeArrayMethods = new Set(['isArray', 'from', 'of'])
const safeNumberMethods = new Set(['isFinite', 'isInteger', 'isNaN', 'isSafeInteger'])
const safePromiseMethods = new Set([
  'resolve',
  'reject',
  'all',
  'allSettled',
  'race',
  'any',
])
const safeReactHooks = new Set([
  'useRef',
  'useState',
  'useCallback',
  'useMemo',
  'useEffect',
  'useLayoutEffect',
  'useSyncExternalStore',
])
const unsafeReflectMethods = new Set([
  'get',
  'set',
  'has',
  'deleteProperty',
  'getOwnPropertyDescriptor',
  'ownKeys',
  'getPrototypeOf',
  'apply',
  'construct',
])
const unsafeObjectMethods = new Set([
  'getOwnPropertyNames',
  'getOwnPropertySymbols',
  'getOwnPropertyDescriptors',
  'getOwnPropertyDescriptor',
  'getPrototypeOf',
  'defineProperty',
  'defineProperties',
])

const containerIterationMethods = new Map<string, 'container' | 'handle' | 'none'>([
  ['map', 'container'],
  ['filter', 'container'],
  ['flatMap', 'container'],
  ['find', 'handle'],
  ['forEach', 'none'],
  ['some', 'none'],
  ['every', 'none'],
])

type Taint = Set<string>

const TAINT_HANDLE = 'handle'
const TAINT_CONTAINER = 'container'
const nsTaint = (fw: string) => `ns:${fw}`
const expTaint = (fw: string, name: string) => `exp:${fw}:${name}`

function isHandleLike(taint: Taint): boolean {
  for (const atom of taint) {
    if (atom !== TAINT_CONTAINER) return true
  }
  return false
}

function mergeTaint(target: Taint, source: Taint): boolean {
  let changed = false
  for (const atom of source) {
    if (!target.has(atom)) {
      target.add(atom)
      changed = true
    }
  }
  return changed
}

function addAtom(target: Taint, atom: string): boolean {
  if (target.has(atom)) return false
  target.add(atom)
  return true
}

function oneSdkFramework(input: string): string | undefined {
  if (input.startsWith('one-virtual:'))
    return macSdkFacadeId.exec(input.slice('one-virtual:'.length))?.[1]
  const full = resolve(input)
  if (full.startsWith(sdkFacades))
    return /^(\w+)(?:\/|\.mjs$)/.exec(full.slice(sdkFacades.length))?.[1]
  return undefined
}

function propKeyName(node: Node, computed: boolean): string | undefined {
  if (!computed) {
    if (node.type === 'Identifier') return node.name
    if (
      node.type === 'Literal' &&
      (typeof node.value === 'string' || typeof node.value === 'number')
    )
      return String(node.value)
    return undefined
  }
  if (node.type === 'Literal' && typeof node.value === 'string') return node.value
  return undefined
}

function stringLiteral(node: Node | null | undefined): string | undefined {
  if (node?.type === 'Literal' && typeof node.value === 'string') return node.value
  if (
    node?.type === 'TemplateLiteral' &&
    node.expressions.length === 0 &&
    node.quasis.length === 1
  )
    return node.quasis[0]!.value.cooked ?? node.quasis[0]!.value.raw
  return undefined
}

function numericLiteral(node: Node | null | undefined): number | undefined {
  if (
    node?.type === 'Literal' &&
    typeof node.value === 'number' &&
    Number.isSafeInteger(node.value)
  )
    return node.value
  return undefined
}

type FacadeMember = {
  name: string
  isStatic: boolean
  ids: number[]
  protocols: string[]
}

type FacadeModuleIndex = {
  id: string
  framework: string
  classes: Map<string, { superName?: string; members: FacadeMember[] }>
  valueObjects: Map<string, FacadeMember[]>
  topExports: Map<string, { ids: number[]; protocols: string[] }>
  localExports: Map<string, string>
  reExports: Map<string, { sourceId: string; importedName: string }>
  exportAllSources: string[]
  fallbackIds: number[]
  fallbackProtocols: string[]
}

function isAstNode(value: unknown): value is Node {
  return (
    value !== null &&
    typeof value === 'object' &&
    'type' in value &&
    'start' in value &&
    'end' in value
  )
}

function collectIdsAndProtocols(root: Node): { ids: number[]; protocols: string[] } {
  const ids: number[] = []
  const protocols: string[] = []

  function visit(node: Node) {
    if (
      node.type === 'Literal' &&
      typeof node.value === 'number' &&
      Number.isSafeInteger(node.value) &&
      node.value > 0
    ) {
      ids.push(node.value)
    } else if (node.type === 'Property') {
      const { key, value } = node
      const name =
        key.type === 'Identifier'
          ? key.name
          : key.type === 'Literal'
            ? key.value
            : undefined
      if (
        name === 'protocol' &&
        value.type === 'Literal' &&
        typeof value.value === 'string'
      )
        protocols.push(value.value)
    }
    for (const key of visitorKeys[node.type] ?? []) {
      const child: unknown = Reflect.get(node, key)
      if (Array.isArray(child)) {
        for (const item of child) if (isAstNode(item)) visit(item)
      } else if (isAstNode(child)) {
        visit(child)
      }
    }
  }

  visit(root)
  return { ids, protocols }
}

function parseFacadeModule(
  module: NativeAotModule,
  framework: string,
): FacadeModuleIndex | null {
  const parsed = parseSync(module.id, module.contents)
  if (parsed.errors.length) return null
  const index: FacadeModuleIndex = {
    id: module.id,
    framework,
    classes: new Map(),
    valueObjects: new Map(),
    topExports: new Map(),
    localExports: new Map(),
    reExports: new Map(),
    exportAllSources: [],
    fallbackIds: [],
    fallbackProtocols: [],
  }

  const addClassMember = (className: string, member: FacadeMember) => {
    let cls = index.classes.get(className)
    if (!cls) {
      cls = { members: [] }
      index.classes.set(className, cls)
    }
    cls.members.push(member)
  }

  for (const stmt of parsed.program.body) {
    if (stmt.type === 'ImportDeclaration') continue

    if (stmt.type === 'ExportAllDeclaration') {
      const target = module.dependencies[stmt.source.value]
      if (target) index.exportAllSources.push(target)
      continue
    }

    if (stmt.type === 'ExportNamedDeclaration') {
      if (stmt.source) {
        const target = module.dependencies[stmt.source.value]
        if (target) {
          for (const spec of stmt.specifiers) {
            const exported = propKeyName(spec.exported, false)
            const imported = propKeyName(spec.local, false)
            if (exported && imported)
              index.reExports.set(exported, { sourceId: target, importedName: imported })
          }
        }
        continue
      }
      if (stmt.declaration) {
        handleDeclaration(stmt.declaration, true)
      }
      for (const spec of stmt.specifiers) {
        const exported = propKeyName(spec.exported, false)
        const local = propKeyName(spec.local, false)
        if (exported && local) index.localExports.set(exported, local)
      }
      continue
    }

    if (
      stmt.type === 'ClassDeclaration' ||
      stmt.type === 'FunctionDeclaration' ||
      stmt.type === 'VariableDeclaration'
    ) {
      handleDeclaration(stmt, false)
      continue
    }

    if (
      stmt.type === 'ExpressionStatement' &&
      stmt.expression.type === 'CallExpression'
    ) {
      const call = stmt.expression
      if (call.callee.type === 'Identifier' && call.callee.name === 'registerSDKClass') {
        const [, clsArg, metaArg] = call.arguments
        if (clsArg?.type === 'Identifier' && metaArg?.type === 'ObjectExpression') {
          const className = clsArg.name
          for (const prop of metaArg.properties) {
            if (prop.type !== 'Property') continue
            const propName = propKeyName(prop.key, prop.computed)
            if (
              (propName === 'properties' || propName === 'methods') &&
              prop.value.type === 'ObjectExpression'
            ) {
              for (const entry of prop.value.properties) {
                if (entry.type !== 'Property') continue
                const memberName = propKeyName(entry.key, entry.computed)
                if (!memberName) continue
                const { ids, protocols } = collectIdsAndProtocols(entry.value)
                addClassMember(className, {
                  name: memberName,
                  isStatic: false,
                  ids,
                  protocols,
                })
              }
            }
          }
        }
        continue
      }
      if (
        call.callee.type === 'Identifier' &&
        call.callee.name === 'registerSDKProtocol'
      ) {
        continue
      }
    }

    const { ids, protocols } = collectIdsAndProtocols(stmt)
    index.fallbackIds.push(...ids)
    index.fallbackProtocols.push(...protocols)
  }

  function handleDeclaration(decl: Node, exported: boolean) {
    if (decl.type === 'ClassDeclaration' && decl.id) {
      const name = decl.id.name
      if (exported) index.localExports.set(name, name)
      const superName =
        decl.superClass?.type === 'Identifier' ? decl.superClass.name : undefined
      let cls = index.classes.get(name)
      if (!cls) {
        cls = { superName, members: [] }
        index.classes.set(name, cls)
      } else if (superName) {
        cls.superName = superName
      }
      for (const item of decl.body.body) {
        if (item.type !== 'MethodDefinition') continue
        const memberName = propKeyName(item.key, item.computed)
        if (!memberName) {
          const { ids, protocols } = collectIdsAndProtocols(item)
          index.fallbackIds.push(...ids)
          index.fallbackProtocols.push(...protocols)
          continue
        }
        const { ids, protocols } = collectIdsAndProtocols(item.value)
        cls.members.push({ name: memberName, isStatic: item.static, ids, protocols })
      }
      return
    }

    if (decl.type === 'FunctionDeclaration' && decl.id) {
      const name = decl.id.name
      if (exported) index.localExports.set(name, name)
      // helper functions inside _calls.mjs ($callSDK0 / $callSDKAsync0) have no dispatch ids
      const { ids, protocols } = collectIdsAndProtocols(decl.body ?? decl)
      if (ids.length || protocols.length) index.topExports.set(name, { ids, protocols })
      return
    }

    if (decl.type === 'VariableDeclaration') {
      for (const d of decl.declarations) {
        if (d.id.type !== 'Identifier' || !d.init) {
          const { ids, protocols } = collectIdsAndProtocols(d)
          index.fallbackIds.push(...ids)
          index.fallbackProtocols.push(...protocols)
          continue
        }
        const name = d.id.name
        if (exported) index.localExports.set(name, name)
        if (d.init.type === 'ObjectExpression') {
          const members: FacadeMember[] = []
          for (const prop of d.init.properties) {
            if (prop.type !== 'Property') {
              const { ids, protocols } = collectIdsAndProtocols(prop)
              index.fallbackIds.push(...ids)
              index.fallbackProtocols.push(...protocols)
              continue
            }
            const memberName = propKeyName(prop.key, prop.computed)
            if (!memberName) {
              const { ids, protocols } = collectIdsAndProtocols(prop)
              index.fallbackIds.push(...ids)
              index.fallbackProtocols.push(...protocols)
              continue
            }
            const { ids, protocols } = collectIdsAndProtocols(prop.value)
            members.push({ name: memberName, isStatic: true, ids, protocols })
          }
          index.valueObjects.set(name, members)
        } else {
          const { ids, protocols } = collectIdsAndProtocols(d.init)
          if (ids.length || protocols.length)
            index.topExports.set(name, { ids, protocols })
        }
      }
    }
  }

  return index
}

type FnNode = OxcFunction | ArrowFunctionExpression

type BindingTarget =
  | { kind: 'localFn'; fn: FnNode }
  | { kind: 'fnParam'; fn: FnNode; index: number }
  | { kind: 'importedFn'; moduleId: string; exportName: string }
  | { kind: 'runtimeHelper'; name: string }
  | { kind: 'nativeHandleHook'; name: string }
  | { kind: 'reactHook'; name: string }
  | { kind: 'promiseSink'; sink: Taint }
  | { kind: 'stateSetter'; state: Taint }
  | { kind: 'nativeHandleRef' }

type Scope = {
  parent: Scope | null
  taints: Map<string, Taint>
  targets: Map<string, BindingTarget>
  numericVars: Set<string>
}

function makeScope(parent: Scope | null): Scope {
  return { parent, taints: new Map(), targets: new Map(), numericVars: new Set() }
}

function lookupTaint(scope: Scope, name: string): Taint | undefined {
  for (let cur: Scope | null = scope; cur; cur = cur.parent) {
    const found = cur.taints.get(name)
    if (found) return found
  }
  return undefined
}

function getOrCreateTaint(scope: Scope, name: string): Taint {
  for (let cur: Scope | null = scope; cur; cur = cur.parent) {
    const found = cur.taints.get(name)
    if (found) return found
  }
  const fresh: Taint = new Set()
  scope.taints.set(name, fresh)
  return fresh
}

function lookupTarget(scope: Scope, name: string): BindingTarget | undefined {
  for (let cur: Scope | null = scope; cur; cur = cur.parent) {
    const found = cur.targets.get(name)
    if (found) return found
  }
  return undefined
}

function isNumericVar(scope: Scope, name: string): boolean {
  for (let cur: Scope | null = scope; cur; cur = cur.parent) {
    if (cur.numericVars.has(name)) return true
  }
  return false
}

type AnalyzedModule = {
  module: NativeAotModule
  program: Program
  rootScope: Scope
  localExports: Map<string, string>
  reExports: Map<string, { sourceId: string; importedName: string }>
  exportAllSources: string[]
  exportFns: Map<string, FnNode>
  exportTaints: Map<string, Taint>
  fnParamTaints: Map<FnNode, Map<number, Taint>>
  fnRestTaints: Map<FnNode, Taint>
  fnReturnTaints: Map<FnNode, Taint>
  fnScopes: Map<FnNode, Scope>
}

export type SdkSelectionDiagnostics = {
  bailedOut: boolean
  bailoutReason?: string
  analyzedModules: number
  usedExports: Record<string, string[]>
  usedStaticMembers: Record<string, Record<string, string[]>>
  usedInstanceMembers: string[]
}

export function discoverOneSdkSelectionWithDiagnostics(
  modules: NativeAotGraph['modules'],
): {
  selection: { entries: Map<string, Set<number>>; protocols: Set<string> } | undefined
  diagnostics: SdkSelectionDiagnostics
} {
  const byId = new Map<string, NativeAotModule>(modules.map((m) => [m.id, m]))
  const hasUIKitContent = byId.has(uikitContentModule)
  // an alias or prop spread can hide the component without changing what its callback receives.
  const receivesNativeHandle = (name: string | undefined) =>
    name === 'onNativeHandle' || (hasUIKitContent && name === 'onView')
  const importersOf = new Map<string, Set<string>>()
  for (const m of modules) {
    for (const dep of Object.values(m.dependencies)) {
      let set = importersOf.get(dep)
      if (!set) {
        set = new Set()
        importersOf.set(dep, set)
      }
      set.add(m.id)
    }
  }

  // Phase 1: parse facade modules
  const facadeById = new Map<string, FacadeModuleIndex>()
  const facadesByFramework = new Map<string, FacadeModuleIndex[]>()
  const frameworkDeclarations = new Map<string, string>()
  let hasMacFacade = false
  for (const m of modules) {
    const framework = oneSdkFramework(m.id)
    if (!framework) continue
    const platform = m.id.startsWith('one-virtual:') ? 'macos' : 'ios'
    hasMacFacade ||= platform === 'macos'
    frameworkDeclarations.set(
      framework,
      resolve(sdkTypesDir, `${platform}-types`, `${framework}.d.ts`),
    )
    const parsed = parseFacadeModule(m, framework)
    if (!parsed) {
      return {
        selection: undefined,
        diagnostics: {
          bailedOut: true,
          bailoutReason: `failed to parse facade ${m.id}`,
          analyzedModules: 0,
          usedExports: {},
          usedStaticMembers: {},
          usedInstanceMembers: [],
        },
      }
    }
    facadeById.set(m.id, parsed)
    const list = facadesByFramework.get(framework) ?? []
    list.push(parsed)
    facadesByFramework.set(framework, list)
  }

  // Resolve an exported symbol from any facade module (index.mjs / Foo.mjs / _barrel.mjs) to its defining local name
  const resolveFacadeExport = (
    moduleId: string,
    exportName: string,
    visited = new Set<string>(),
  ): { framework: string; localName: string } | undefined => {
    const visitKey = `${moduleId}\0${exportName}`
    if (visited.has(visitKey)) return undefined
    visited.add(visitKey)
    const facade = facadeById.get(moduleId)
    if (!facade) return undefined
    const local = facade.localExports.get(exportName)
    if (local !== undefined) return { framework: facade.framework, localName: local }
    const re = facade.reExports.get(exportName)
    if (re) return resolveFacadeExport(re.sourceId, re.importedName, visited)
    for (const src of facade.exportAllSources) {
      const found = resolveFacadeExport(src, exportName, visited)
      if (found) return found
    }
    return undefined
  }

  const primitiveInstanceMembers = computePrimitiveInstanceMembers(
    frameworkDeclarations.values(),
  )

  const usedExports = new Map<string, Set<string>>()
  const usedStaticMembers = new Map<string, Map<string, Set<string>>>()
  const usedInstanceMembers = new Set<string>()
  const directLiteralEntries = new Map<string, Set<number>>()
  const directProtocols = new Set<string>()

  const addUsedExport = (fw: string, name: string) => {
    let set = usedExports.get(fw)
    if (!set) {
      set = new Set()
      usedExports.set(fw, set)
    }
    set.add(name)
  }

  const addUsedStatic = (fw: string, owner: string, member: string) => {
    let byOwner = usedStaticMembers.get(fw)
    if (!byOwner) {
      byOwner = new Map()
      usedStaticMembers.set(fw, byOwner)
    }
    let set = byOwner.get(owner)
    if (!set) {
      set = new Set()
      byOwner.set(owner, set)
    }
    set.add(member)
  }

  let bailedOut = false
  let retainFacade = false
  let bailoutReason: string | undefined
  const bail = (reason: string) => {
    if (!bailedOut) {
      bailedOut = true
      bailoutReason = reason
    }
  }

  // Phase 2: inter-procedural SDK-handle taint analysis
  const analyzed = new Map<string, AnalyzedModule>()
  const worklist = new Set<string>()
  const unresolvedMethods = new Map<string, string>()

  const enqueue = (moduleId: string) => {
    if (facadeById.has(moduleId) || sdkRuntimeFiles.has(moduleId)) return
    if (byId.has(moduleId)) worklist.add(moduleId)
  }

  const getAnalyzed = (moduleId: string): AnalyzedModule | null => {
    if (facadeById.has(moduleId) || sdkRuntimeFiles.has(moduleId)) return null
    const existing = analyzed.get(moduleId)
    if (existing) return existing
    const mod = byId.get(moduleId)
    if (!mod) return null
    const parsed = parseSync(mod.id, mod.contents, {
      lang: mod.loader === 'json' ? 'js' : mod.loader,
      sourceType: 'unambiguous',
    })
    if (parsed.errors.length) {
      bail(`parse error in ${mod.id}`)
      return null
    }
    const rootScope = makeScope(null)
    const info: AnalyzedModule = {
      module: mod,
      program: parsed.program,
      rootScope,
      localExports: new Map(),
      reExports: new Map(),
      exportAllSources: [],
      exportFns: new Map(),
      exportTaints: new Map(),
      fnParamTaints: new Map(),
      fnRestTaints: new Map(),
      fnReturnTaints: new Map(),
      fnScopes: new Map(),
    }
    analyzed.set(moduleId, info)

    // Index top-level declarations, imports, and exports
    const topFns = new Map<string, FnNode>()
    for (const stmt of parsed.program.body) {
      if (stmt.type === 'FunctionDeclaration' && stmt.id) {
        topFns.set(stmt.id.name, stmt)
        rootScope.targets.set(stmt.id.name, { kind: 'localFn', fn: stmt })
      } else if (stmt.type === 'VariableDeclaration') {
        for (const decl of stmt.declarations) {
          if (
            decl.id.type === 'Identifier' &&
            decl.init &&
            (decl.init.type === 'FunctionExpression' ||
              decl.init.type === 'ArrowFunctionExpression')
          ) {
            topFns.set(decl.id.name, decl.init)
            rootScope.targets.set(decl.id.name, { kind: 'localFn', fn: decl.init })
          }
        }
      } else if (stmt.type === 'ExportNamedDeclaration') {
        if (stmt.source) {
          const targetId = mod.dependencies[stmt.source.value]
          if (targetId) {
            for (const spec of stmt.specifiers) {
              const exported = propKeyName(spec.exported, false)
              const imported = propKeyName(spec.local, false)
              if (exported && imported)
                info.reExports.set(exported, {
                  sourceId: targetId,
                  importedName: imported,
                })
            }
          }
        } else {
          if (stmt.declaration?.type === 'FunctionDeclaration' && stmt.declaration.id) {
            const name = stmt.declaration.id.name
            topFns.set(name, stmt.declaration)
            rootScope.targets.set(name, { kind: 'localFn', fn: stmt.declaration })
            info.localExports.set(name, name)
            info.exportFns.set(name, stmt.declaration)
          } else if (stmt.declaration?.type === 'VariableDeclaration') {
            for (const decl of stmt.declaration.declarations) {
              if (decl.id.type === 'Identifier') {
                const name = decl.id.name
                info.localExports.set(name, name)
                if (
                  decl.init &&
                  (decl.init.type === 'FunctionExpression' ||
                    decl.init.type === 'ArrowFunctionExpression')
                ) {
                  topFns.set(name, decl.init)
                  rootScope.targets.set(name, { kind: 'localFn', fn: decl.init })
                  info.exportFns.set(name, decl.init)
                }
              }
            }
          } else if (
            stmt.declaration?.type === 'ClassDeclaration' &&
            stmt.declaration.id
          ) {
            info.localExports.set(stmt.declaration.id.name, stmt.declaration.id.name)
          }
          for (const spec of stmt.specifiers) {
            const exported = propKeyName(spec.exported, false)
            const local = propKeyName(spec.local, false)
            if (exported && local) info.localExports.set(exported, local)
          }
        }
      } else if (stmt.type === 'ExportDefaultDeclaration') {
        if (
          stmt.declaration.type === 'FunctionDeclaration' ||
          stmt.declaration.type === 'FunctionExpression' ||
          stmt.declaration.type === 'ArrowFunctionExpression'
        ) {
          if (stmt.declaration.type === 'FunctionDeclaration' && stmt.declaration.id) {
            topFns.set(stmt.declaration.id.name, stmt.declaration)
            rootScope.targets.set(stmt.declaration.id.name, {
              kind: 'localFn',
              fn: stmt.declaration,
            })
          }
          info.exportFns.set('default', stmt.declaration)
        } else if (stmt.declaration.type === 'Identifier') {
          info.localExports.set('default', stmt.declaration.name)
        }
      } else if (stmt.type === 'ExportAllDeclaration') {
        const targetId = mod.dependencies[stmt.source.value]
        if (targetId) info.exportAllSources.push(targetId)
      }
    }

    for (const [exported, local] of info.localExports) {
      const fn = topFns.get(local)
      if (fn) info.exportFns.set(exported, fn)
    }

    // Check imports
    const runtimeImportSpecifiers = new Set<string>()
    const safeRuntimeNodes = new Set<Node>()
    const directWireCallLocals = new Set<string>()
    const wireCallRefNodes = new Set<Node>()
    const uikitContentImports = new Set<string>()
    const uikitContentBindings = new Set<string>()
    const uikitContentImportNodes = new Set<Node>()

    for (const stmt of parsed.program.body) {
      if (
        stmt.type === 'ExportNamedDeclaration' &&
        stmt.source &&
        mod.id === iosNamespaceModule &&
        mod.dependencies[stmt.source.value] === uikitContentModule
      ) {
        uikitContentImports.add(stmt.source.value)
        continue
      }
      if (stmt.type !== 'ImportDeclaration') continue
      const spec = stmt.source.value
      const depId = mod.dependencies[spec]
      if (!depId) continue
      if (depId === uikitContentModule) {
        uikitContentImports.add(spec)
        if (stmt.importKind !== 'type') {
          for (const item of stmt.specifiers) {
            if (item.type === 'ImportNamespaceSpecifier')
              bail(`UIKit content namespace escaped in ${mod.id}`)
            if (
              item.type === 'ImportSpecifier' &&
              item.importKind !== 'type' &&
              propKeyName(item.imported, false) === 'UIKitContent'
            ) {
              uikitContentBindings.add(item.local.name)
              uikitContentImportNodes.add(item.imported)
              uikitContentImportNodes.add(item.local)
            }
          }
        }
      }

      if (facadeById.has(depId)) {
        const facade = facadeById.get(depId)!
        if (stmt.importKind === 'type') continue
        for (const s of stmt.specifiers) {
          if (s.type === 'ImportNamespaceSpecifier') {
            addAtom(getOrCreateTaint(rootScope, s.local.name), nsTaint(facade.framework))
          } else if (s.type === 'ImportSpecifier') {
            if (s.importKind === 'type') continue
            const imported = propKeyName(s.imported, false)
            if (!imported) {
              bail(`non-identifier facade import in ${mod.id}`)
              return info
            }
            const resolved = resolveFacadeExport(depId, imported)
            const canonical = resolved?.localName ?? imported
            const fw = resolved?.framework ?? facade.framework
            addUsedExport(fw, canonical)
            addAtom(getOrCreateTaint(rootScope, s.local.name), expTaint(fw, canonical))
          } else if (s.type === 'ImportDefaultSpecifier') {
            bail(`default import from facade ${spec} in ${mod.id}`)
            return info
          }
        }
        continue
      }

      if (sdkRuntimeFiles.has(depId)) {
        runtimeImportSpecifiers.add(spec)
        safeRuntimeNodes.add(stmt.source)
        if (stmt.importKind === 'type') continue
        for (const s of stmt.specifiers) {
          if (s.type !== 'ImportSpecifier') {
            bail(`non-named import from sdk runtime in ${mod.id}`)
            return info
          }
          if (s.importKind === 'type') continue
          const imported = propKeyName(s.imported, false)
          if (!imported) {
            bail(`invalid sdk runtime import in ${mod.id}`)
            return info
          }
          if (imported === 'callSDK' || imported === 'callSDKAsync') {
            directWireCallLocals.add(s.local.name)
            wireCallRefNodes.add(s.imported)
            wireCallRefNodes.add(s.local)
            rootScope.targets.set(s.local.name, { kind: 'runtimeHelper', name: imported })
          } else if (sdkSafeRuntimeImports.has(imported)) {
            rootScope.targets.set(s.local.name, { kind: 'runtimeHelper', name: imported })
          } else {
            bail(`unknown sdk runtime import ${imported} in ${mod.id}`)
            return info
          }
        }
        continue
      }

      if (depId === nativeHandleFile) {
        if (stmt.importKind === 'type') continue
        for (const s of stmt.specifiers) {
          if (s.type === 'ImportSpecifier' && s.importKind !== 'type') {
            const imported = propKeyName(s.imported, false)
            if (imported)
              rootScope.targets.set(s.local.name, {
                kind: 'nativeHandleHook',
                name: imported,
              })
          } else if (s.type === 'ImportNamespaceSpecifier') {
            bail(`namespace import of nativeHandle in ${mod.id}`)
            return info
          }
        }
        continue
      }

      if (spec === 'react') {
        if (stmt.importKind === 'type') continue
        for (const s of stmt.specifiers) {
          if (s.type === 'ImportSpecifier' && s.importKind !== 'type') {
            const imported = propKeyName(s.imported, false)
            if (imported && safeReactHooks.has(imported))
              rootScope.targets.set(s.local.name, { kind: 'reactHook', name: imported })
          }
        }
        continue
      }

      // Regular app/library module import
      if (stmt.importKind === 'type') continue
      for (const s of stmt.specifiers) {
        if (s.type === 'ImportSpecifier' && s.importKind !== 'type') {
          const imported = propKeyName(s.imported, false)
          if (imported) {
            rootScope.targets.set(s.local.name, {
              kind: 'importedFn',
              moduleId: depId,
              exportName: imported,
            })
          }
        } else if (s.type === 'ImportDefaultSpecifier') {
          rootScope.targets.set(s.local.name, {
            kind: 'importedFn',
            moduleId: depId,
            exportName: 'default',
          })
        }
      }
    }

    // Preserve existing escape check for sdkRuntimeFiles (require / dynamic import / callSDK escaping)
    if (
      Object.entries(mod.dependencies).some(
        ([spec, dep]) => dep === uikitContentModule && !uikitContentImports.has(spec),
      )
    )
      bail(`UIKit content callback escaped in ${mod.id}`)
    const checkUIKitContentEscape =
      !mod.id.startsWith(oneV3SrcRoot) &&
      hasUIKitContent &&
      mod.contents.includes('UIKitContent')
    if (
      runtimeImportSpecifiers.size > 0 ||
      uikitContentBindings.size > 0 ||
      checkUIKitContentEscape
    ) {
      const seen = new Set<string>()
      new Visitor({
        Literal(node) {
          if (typeof node.value !== 'string' || !runtimeImportSpecifiers.has(node.value))
            return
          seen.add(node.value)
          if (!safeRuntimeNodes.has(node))
            bail(`sdk runtime specifier escaped in ${mod.id}`)
        },
        CallExpression(node) {
          if (
            node.callee.type !== 'Identifier' ||
            !directWireCallLocals.has(node.callee.name)
          )
            return
          const [table, symbol] = node.arguments
          const tableName = stringLiteral(table)
          const symbolId = numericLiteral(symbol)
          if (!tableName || symbolId === undefined) return
          const tableFramework = /^(\w+)_[a-f0-9]{16}$/.exec(tableName)?.[1]
          if (tableFramework) {
            const fw = tableFramework.replace(/_macos$/, '')
            const set = directLiteralEntries.get(fw) ?? new Set<number>()
            set.add(symbolId)
            directLiteralEntries.set(fw, set)
          }
          wireCallRefNodes.add(node.callee)
        },
        MemberExpression(node) {
          if (
            checkUIKitContentEscape &&
            propKeyName(node.property, node.computed) === 'UIKitContent'
          )
            bail(`UIKit content callback escaped in ${mod.id}`)
        },
        ObjectPattern(node) {
          if (
            checkUIKitContentEscape &&
            node.properties.some(
              (prop) =>
                prop.type === 'Property' &&
                propKeyName(prop.key, prop.computed) === 'UIKitContent',
            )
          )
            bail(`UIKit content callback escaped in ${mod.id}`)
        },
        Identifier(node) {
          if (directWireCallLocals.has(node.name) && !wireCallRefNodes.has(node))
            bail(`wire call function ${node.name} escaped in ${mod.id}`)
          if (uikitContentBindings.has(node.name) && !uikitContentImportNodes.has(node))
            bail(`UIKit content callback escaped in ${mod.id}`)
        },
      }).visit(parsed.program)
      if (seen.size !== runtimeImportSpecifiers.size)
        bail(`sdk runtime import mismatch in ${mod.id}`)
    }

    return info
  }

  // Resolve an exported function across re-export chains
  const resolveExportedFn = (
    moduleId: string,
    exportName: string,
    visited = new Set<string>(),
  ): { mod: AnalyzedModule; fn: FnNode } | undefined => {
    const key = `${moduleId}\0${exportName}`
    if (visited.has(key)) return undefined
    visited.add(key)
    const mod = getAnalyzed(moduleId)
    if (!mod) return undefined
    const direct = mod.exportFns.get(exportName)
    if (direct) return { mod, fn: direct }
    const re = mod.reExports.get(exportName)
    if (re) return resolveExportedFn(re.sourceId, re.importedName, visited)
    for (const src of mod.exportAllSources) {
      const found = resolveExportedFn(src, exportName, visited)
      if (found) return found
    }
    return undefined
  }

  const resolveExportedTaint = (
    moduleId: string,
    exportName: string,
    visited = new Set<string>(),
  ): Taint | undefined => {
    const key = `${moduleId}\0${exportName}`
    if (visited.has(key)) return undefined
    visited.add(key)
    if (facadeById.has(moduleId)) {
      const resolved = resolveFacadeExport(moduleId, exportName)
      const fw = resolved?.framework ?? facadeById.get(moduleId)!.framework
      const canonical = resolved?.localName ?? exportName
      addUsedExport(fw, canonical)
      return new Set([expTaint(fw, canonical)])
    }
    const mod = analyzed.get(moduleId)
    if (!mod) return undefined
    const direct = mod.exportTaints.get(exportName)
    if (direct && direct.size > 0) return direct
    const re = mod.reExports.get(exportName)
    if (re) return resolveExportedTaint(re.sourceId, re.importedName, visited)
    for (const src of mod.exportAllSources) {
      const found = resolveExportedTaint(src, exportName, visited)
      if (found) return found
    }
    return undefined
  }

  // Seed worklist with every module that touches facades, sdk runtime, nativeHandle, or onNativeHandle
  for (const m of modules) {
    if (facadeById.has(m.id) || sdkRuntimeFiles.has(m.id)) continue
    const deps = Object.values(m.dependencies)
    if (
      deps.some(
        (d) =>
          facadeById.has(d) ||
          sdkRuntimeFiles.has(d) ||
          d === nativeHandleFile ||
          d === uikitContentModule,
      ) ||
      m.contents.includes('onNativeHandle') ||
      (hasUIKitContent && m.contents.includes('onView')) ||
      m.contents.includes('UIKitContent')
    ) {
      enqueue(m.id)
    }
  }

  const propagateArgToFn = (
    targetMod: AnalyzedModule,
    fn: FnNode,
    paramIndex: number,
    taint: Taint,
  ) => {
    if (!taint.size) return
    let params = targetMod.fnParamTaints.get(fn)
    if (!params) {
      params = new Map()
      targetMod.fnParamTaints.set(fn, params)
    }
    let paramTaint = params.get(paramIndex)
    if (!paramTaint) {
      paramTaint = new Set()
      params.set(paramIndex, paramTaint)
    }
    if (mergeTaint(paramTaint, taint)) enqueue(targetMod.module.id)
  }

  // a function that calls its own parameter hands that callback the taints it
  // passes; each call site binds the functions it passes to the parameter.
  const paramCallTaints = new Map<FnNode, Map<number, Taint>>()
  const paramCallbacks = new Map<
    FnNode,
    Map<number, { mod: AnalyzedModule; fn: FnNode }[]>
  >()

  const taintAllFnParams = (targetMod: AnalyzedModule, fn: FnNode, taint: Taint) => {
    const count = fn.params.length
    for (let i = 0; i < count; i++) {
      const p = fn.params[i]!
      if (p.type === 'RestElement') {
        let rest = targetMod.fnRestTaints.get(fn)
        if (!rest) {
          rest = new Set()
          targetMod.fnRestTaints.set(fn, rest)
        }
        if (mergeTaint(rest, taint)) enqueue(targetMod.module.id)
      } else {
        propagateArgToFn(targetMod, fn, i, taint)
      }
    }
  }

  // Analyze one module to update its internal taints, member accesses, and outgoing edges
  const analyzeModuleFlow = (mod: AnalyzedModule) => {
    unresolvedMethods.delete(mod.module.id)
    // Sync imported value taints from already-analyzed dependencies
    for (const stmt of mod.program.body) {
      if (stmt.type !== 'ImportDeclaration' || stmt.importKind === 'type') continue
      const depId = mod.module.dependencies[stmt.source.value]
      if (!depId || facadeById.has(depId) || sdkRuntimeFiles.has(depId)) continue
      for (const s of stmt.specifiers) {
        if (s.type === 'ImportSpecifier' && s.importKind !== 'type') {
          const imported = propKeyName(s.imported, false)
          if (!imported) continue
          const depTaint = resolveExportedTaint(depId, imported)
          if (depTaint?.size)
            mergeTaint(getOrCreateTaint(mod.rootScope, s.local.name), depTaint)
        } else if (s.type === 'ImportDefaultSpecifier') {
          const depTaint = resolveExportedTaint(depId, 'default')
          if (depTaint?.size)
            mergeTaint(getOrCreateTaint(mod.rootScope, s.local.name), depTaint)
        } else if (s.type === 'ImportNamespaceSpecifier') {
          const depMod = analyzed.get(depId)
          if (depMod && [...depMod.exportTaints.values()].some((t) => t.size > 0)) {
            addAtom(getOrCreateTaint(mod.rootScope, s.local.name), TAINT_CONTAINER)
          }
        }
      }
    }

    const bindPattern = (pattern: Node, taint: Taint, scope: Scope) => {
      if (!taint.size) return
      if (pattern.type === 'Identifier') {
        mergeTaint(getOrCreateTaint(scope, pattern.name), taint)
        return
      }
      if (pattern.type === 'AssignmentPattern') {
        bindPattern(pattern.left, taint, scope)
        evalExpr(pattern.right, scope)
        return
      }
      if (pattern.type === 'RestElement') {
        if (isHandleLike(taint)) {
          bail(`rest destructuring on SDK handle/facade in ${mod.module.id}`)
          return
        }
        bindPattern(pattern.argument, new Set([TAINT_CONTAINER]), scope)
        return
      }
      if (pattern.type === 'ObjectPattern') {
        for (const prop of pattern.properties) {
          if (prop.type === 'RestElement') {
            if (isHandleLike(taint)) {
              bail(`object rest destructuring on SDK handle/facade in ${mod.module.id}`)
              return
            }
            bindPattern(prop.argument, new Set([TAINT_CONTAINER]), scope)
            continue
          }
          const key = propKeyName(prop.key, prop.computed)
          if (!key) {
            if (isHandleLike(taint)) {
              bail(`computed destructuring on SDK handle/facade in ${mod.module.id}`)
              return
            }
            bindPattern(prop.value, new Set([TAINT_HANDLE]), scope)
            continue
          }
          const read = readPropertyTaint(taint, key)
          bindPattern(prop.value, read, scope)
        }
        return
      }
      if (pattern.type === 'ArrayPattern') {
        for (const elem of pattern.elements) {
          if (!elem) continue
          if (elem.type === 'RestElement') {
            bindPattern(elem.argument, new Set([TAINT_CONTAINER]), scope)
          } else {
            bindPattern(elem, new Set([TAINT_HANDLE]), scope)
          }
        }
      }
    }

    const readPropertyTaint = (objTaint: Taint, propName: string): Taint => {
      const out: Taint = new Set()
      for (const atom of objTaint) {
        if (atom.startsWith('ns:')) {
          const fw = atom.slice(3)
          // Resolve canonical export name through the framework's index/barrel if available
          const indexId = sdkFacades + fw + '/index.mjs'
          const resolved = resolveFacadeExport(indexId, propName)
          const canonical = resolved?.localName ?? propName
          const resolvedFw = resolved?.framework ?? fw
          addUsedExport(resolvedFw, canonical)
          out.add(expTaint(resolvedFw, canonical))
        } else if (atom.startsWith('exp:')) {
          const rest = atom.slice(4)
          const colon = rest.indexOf(':')
          const fw = rest.slice(0, colon)
          const owner = rest.slice(colon + 1)
          addUsedStatic(fw, owner, propName)
          const declarations = frameworkDeclarations.get(fw)
          if (
            !declarations ||
            !frameworkReturnKinds(declarations).staticPrimitive.has(
              `${owner}.${propName}`,
            )
          )
            out.add(TAINT_HANDLE)
        } else if (atom === TAINT_HANDLE) {
          usedInstanceMembers.add(propName)
          if (!primitiveInstanceMembers.has(propName)) out.add(TAINT_HANDLE)
        } else if (atom === TAINT_CONTAINER) {
          out.add(TAINT_HANDLE)
        }
      }
      return out
    }

    const isProvablyNumeric = (node: Node, scope: Scope): boolean => {
      if (node.type === 'Literal') return typeof node.value === 'number'
      if (node.type === 'Identifier') return isNumericVar(scope, node.name)
      if (node.type === 'UnaryExpression')
        return node.operator === '+' || node.operator === '-'
      if (node.type === 'UpdateExpression') return true
      if (node.type === 'BinaryExpression') {
        return ['-', '*', '/', '%', '**', '<<', '>>', '>>>', '&', '|', '^'].includes(
          node.operator,
        )
      }
      if (
        node.type === 'MemberExpression' &&
        !node.computed &&
        node.property.type === 'Identifier'
      )
        return node.property.name === 'length'
      return false
    }

    const isForwardedNativeHandleProp = (node: Node): boolean => {
      if (!mod.module.id.startsWith(oneV3SrcRoot)) return false
      if (node.type === 'Identifier')
        return (
          node.name === 'onNativeHandle' ||
          node.name === 'onScreenHandle' ||
          node.name === 'callback' ||
          (mod.module.id === uikitContentModule && node.name === 'onView')
        )
      if (
        node.type === 'MemberExpression' &&
        !node.computed &&
        node.property.type === 'Identifier'
      )
        return node.property.name === 'onNativeHandle'
      if (node.type === 'ChainExpression')
        return isForwardedNativeHandleProp(node.expression)
      return false
    }

    const passTaintToCallbackExpr = (
      expr: Node,
      scope: Scope,
      paramTaints: Taint[] | 'allHandle',
      context: string,
    ): Taint => {
      if (
        expr.type === 'TSAsExpression' ||
        expr.type === 'TSSatisfiesExpression' ||
        expr.type === 'TSNonNullExpression' ||
        expr.type === 'ParenthesizedExpression'
      ) {
        return passTaintToCallbackExpr(expr.expression, scope, paramTaints, context)
      }
      if (expr.type === 'ConditionalExpression') {
        evalExpr(expr.test, scope)
        const out = passTaintToCallbackExpr(expr.consequent, scope, paramTaints, context)
        mergeTaint(
          out,
          passTaintToCallbackExpr(expr.alternate, scope, paramTaints, context),
        )
        return out
      }
      if (
        expr.type === 'LogicalExpression' &&
        (expr.operator === '||' || expr.operator === '??')
      ) {
        const out = passTaintToCallbackExpr(expr.left, scope, paramTaints, context)
        mergeTaint(out, passTaintToCallbackExpr(expr.right, scope, paramTaints, context))
        return out
      }
      if (
        (context.includes('onNativeHandle') || context.startsWith('useNativeHandle')) &&
        isForwardedNativeHandleProp(expr)
      ) {
        return new Set()
      }
      if (expr.type === 'FunctionExpression' || expr.type === 'ArrowFunctionExpression') {
        if (paramTaints === 'allHandle') {
          taintAllFnParams(mod, expr, new Set([TAINT_HANDLE]))
        } else {
          for (let i = 0; i < paramTaints.length; i++)
            propagateArgToFn(mod, expr, i, paramTaints[i]!)
        }
        evalFunction(expr, scope)
        return mod.fnReturnTaints.get(expr) ?? new Set()
      }
      if (expr.type === 'Identifier') {
        const target = lookupTarget(scope, expr.name)
        if (target?.kind === 'promiseSink') {
          if (paramTaints === 'allHandle') addAtom(target.sink, TAINT_HANDLE)
          else for (const t of paramTaints) mergeTaint(target.sink, t)
          return new Set()
        }

        if (target?.kind === 'localFn') {
          if (paramTaints === 'allHandle')
            taintAllFnParams(mod, target.fn, new Set([TAINT_HANDLE]))
          else
            for (let i = 0; i < paramTaints.length; i++)
              propagateArgToFn(mod, target.fn, i, paramTaints[i]!)
          return mod.fnReturnTaints.get(target.fn) ?? new Set()
        }
        if (target?.kind === 'importedFn') {
          const resolved = resolveExportedFn(target.moduleId, target.exportName)
          if (resolved) {
            if (paramTaints === 'allHandle')
              taintAllFnParams(resolved.mod, resolved.fn, new Set([TAINT_HANDLE]))
            else
              for (let i = 0; i < paramTaints.length; i++)
                propagateArgToFn(resolved.mod, resolved.fn, i, paramTaints[i]!)
            return resolved.mod.fnReturnTaints.get(resolved.fn) ?? new Set()
          }
        }
      }
      if (
        expr.type === 'CallExpression' &&
        expr.callee.type === 'Identifier' &&
        expr.arguments[0]
      ) {
        const calleeTarget = lookupTarget(scope, expr.callee.name)
        if (calleeTarget?.kind === 'reactHook' && calleeTarget.name === 'useCallback') {
          return passTaintToCallbackExpr(expr.arguments[0], scope, paramTaints, context)
        }
      }
      if (expr.type === 'Literal' && (expr.value === null || expr.value === undefined)) {
        return new Set()
      }
      if (expr.type === 'Identifier' && expr.name === 'undefined') {
        return new Set()
      }
      if (expr.type === 'UnaryExpression' && expr.operator === 'void') {
        evalExpr(expr.argument, scope)
        return new Set()
      }
      // an opaque native handle callback can reach any bundled member. keep
      // scanning for direct dispatcher escapes, which require the full sdk.
      if (facadeById.size && !hasMacFacade && context.startsWith('onNativeHandle '))
        retainFacade = true
      else if (paramTaints === 'allHandle' || paramTaints.some((taint) => taint.size))
        bail(`unresolved callback for ${context} in ${mod.module.id}`)
      return new Set()
    }

    const taintCallbacksInArg = (arg: Node, scope: Scope) => {
      if (arg.type === 'FunctionExpression' || arg.type === 'ArrowFunctionExpression') {
        passTaintToCallbackExpr(arg, scope, 'allHandle', 'sdk callback arg')
        return
      }
      if (arg.type === 'ObjectExpression') {
        for (const prop of arg.properties) {
          if (prop.type === 'Property') taintCallbacksInArg(prop.value, scope)
        }
        return
      }
      if (arg.type === 'ArrayExpression') {
        for (const el of arg.elements) if (el) taintCallbacksInArg(el, scope)
        return
      }
      if (arg.type === 'Identifier') {
        const target = lookupTarget(scope, arg.name)

        if (target?.kind === 'localFn') {
          taintAllFnParams(mod, target.fn, new Set([TAINT_HANDLE]))
        } else if (target?.kind === 'importedFn') {
          const resolved = resolveExportedFn(target.moduleId, target.exportName)
          if (resolved)
            taintAllFnParams(resolved.mod, resolved.fn, new Set([TAINT_HANDLE]))
        }
      }
    }

    const bindCallbackArgs = (callee: FnNode, args: readonly Node[], scope: Scope) => {
      args.forEach((arg, index) => {
        let callback: FnNode | undefined
        if (arg.type === 'FunctionExpression' || arg.type === 'ArrowFunctionExpression')
          callback = arg
        else if (arg.type === 'Identifier') {
          const target = lookupTarget(scope, arg.name)
          if (target?.kind === 'localFn') callback = target.fn
        }
        if (!callback) return
        const byIndex =
          paramCallbacks.get(callee) ??
          new Map<number, { mod: AnalyzedModule; fn: FnNode }[]>()
        paramCallbacks.set(callee, byIndex)
        const bound = byIndex.get(index) ?? []
        byIndex.set(index, bound)
        if (!bound.some((entry) => entry.fn === callback))
          bound.push({ mod, fn: callback })
        const pending = paramCallTaints.get(callee)?.get(index)
        if (pending?.size) taintAllFnParams(mod, callback, pending)
      })
    }

    // functions on the way in, each with whether it called itself
    const evaluating = new Map<FnNode, boolean>()
    const evalFunction = (fn: FnNode, parentScope: Scope) => {
      if (evaluating.has(fn)) {
        evaluating.set(fn, true)
        return
      }
      evaluating.set(fn, false)
      let fnScope = mod.fnScopes.get(fn)
      if (!fnScope) {
        fnScope = makeScope(parentScope)
        mod.fnScopes.set(fn, fnScope)
      }
      const paramTaints = mod.fnParamTaints.get(fn)
      const restTaint = mod.fnRestTaints.get(fn)
      for (let i = 0; i < fn.params.length; i++) {
        const param = fn.params[i]!
        if (param.type === 'RestElement') {
          if (restTaint?.size)
            bindPattern(param.argument, new Set([TAINT_CONTAINER]), fnScope)
        } else {
          if (param.type === 'Identifier' && !fnScope.targets.has(param.name))
            fnScope.targets.set(param.name, { kind: 'fnParam', fn, index: i })
          const pt = paramTaints?.get(i)
          if (pt?.size) bindPattern(param, pt, fnScope)
          else if (param.type === 'AssignmentPattern') evalExpr(param.right, fnScope)
        }
      }
      const ret = mod.fnReturnTaints.get(fn) ?? new Set<string>()
      mod.fnReturnTaints.set(fn, ret)
      const known = ret.size
      if (fn.body) {
        if (fn.body.type === 'BlockStatement') {
          evalBlock(fn.body.body, fnScope, ret)
        } else {
          const exprTaint = evalExpr(fn.body, fnScope)
          if (mergeTaint(ret, exprTaint)) notifyImporters()
        }
      }
      // the calls it made to itself saw only what it was known to return by then
      if (evaluating.get(fn) && ret.size > known) enqueue(mod.module.id)
      evaluating.delete(fn)
    }

    const notifyImporters = () => {
      for (const imp of importersOf.get(mod.module.id) ?? []) enqueue(imp)
    }

    const evalBlock = (
      stmts: readonly Node[],
      scope: Scope,
      returnTaint: Taint | null,
    ) => {
      // Pre-register nested function declarations in this block
      for (const stmt of stmts) {
        if (stmt.type === 'FunctionDeclaration' && stmt.id) {
          scope.targets.set(stmt.id.name, { kind: 'localFn', fn: stmt })
        }
      }
      for (const stmt of stmts) {
        if (bailedOut) return
        evalStmt(stmt, scope, returnTaint)
      }
    }

    const isPrimitiveLiteral = (node: Node): boolean =>
      node.type === 'Literal' &&
      (typeof node.value === 'string' ||
        typeof node.value === 'number' ||
        typeof node.value === 'boolean' ||
        node.value === null)

    const primitiveTypeofNames = new Set([
      'string',
      'number',
      'boolean',
      'undefined',
      'bigint',
      'symbol',
    ])

    // variables provably narrowed to JS primitives (never SDKHandle or objects) when `test` is truthy
    const narrowedPrimitives = (test: Node): Set<string> => {
      if (test.type === 'ParenthesizedExpression')
        return narrowedPrimitives(test.expression)
      if (test.type === 'BinaryExpression' && test.operator === '===') {
        if (
          test.left.type === 'UnaryExpression' &&
          test.left.operator === 'typeof' &&
          test.left.argument.type === 'Identifier'
        ) {
          const lit = stringLiteral(test.right)
          if (lit && primitiveTypeofNames.has(lit))
            return new Set([test.left.argument.name])
        }
        if (
          test.right.type === 'UnaryExpression' &&
          test.right.operator === 'typeof' &&
          test.right.argument.type === 'Identifier'
        ) {
          const lit = stringLiteral(test.left)
          if (lit && primitiveTypeofNames.has(lit))
            return new Set([test.right.argument.name])
        }
        if (test.left.type === 'Identifier' && isPrimitiveLiteral(test.right))
          return new Set([test.left.name])
        if (test.right.type === 'Identifier' && isPrimitiveLiteral(test.left))
          return new Set([test.right.name])
      }
      if (test.type === 'LogicalExpression' && test.operator === '&&') {
        const out = narrowedPrimitives(test.left)
        for (const name of narrowedPrimitives(test.right)) out.add(name)
        return out
      }
      if (test.type === 'LogicalExpression' && test.operator === '||') {
        const left = narrowedPrimitives(test.left)
        if (!left.size) return left
        const right = narrowedPrimitives(test.right)
        const out = new Set<string>()
        for (const name of left) if (right.has(name)) out.add(name)
        return out
      }
      return new Set()
    }

    const withNarrowedPrimitives = (scope: Scope, names: Set<string>): Scope => {
      if (!names.size) return scope
      const child = makeScope(scope)
      for (const name of names) child.taints.set(name, new Set())
      return child
    }

    const evalStmt = (stmt: Node, scope: Scope, returnTaint: Taint | null) => {
      if (bailedOut) return
      switch (stmt.type) {
        case 'ImportDeclaration':
        case 'EmptyStatement':
        case 'DebuggerStatement':
        case 'BreakStatement':
        case 'ContinueStatement':
        case 'TSTypeAliasDeclaration':
        case 'TSInterfaceDeclaration':
        case 'TSEnumDeclaration':
        case 'TSModuleDeclaration':
          return

        case 'ExportAllDeclaration':
          return

        case 'ExportNamedDeclaration':
          if (stmt.declaration) evalStmt(stmt.declaration, scope, returnTaint)
          return

        case 'ExportDefaultDeclaration': {
          if (
            stmt.declaration.type === 'FunctionDeclaration' ||
            stmt.declaration.type === 'FunctionExpression' ||
            stmt.declaration.type === 'ArrowFunctionExpression'
          ) {
            evalFunction(stmt.declaration, scope)
          } else {
            const t = evalExpr(stmt.declaration, scope)
            if (t.size) {
              const exp = mod.exportTaints.get('default') ?? new Set()
              mod.exportTaints.set('default', exp)
              if (mergeTaint(exp, t)) notifyImporters()
            }
          }
          return
        }

        case 'ExpressionStatement':
          evalExpr(stmt.expression, scope)
          return

        case 'BlockStatement':
          evalBlock(stmt.body, makeScope(scope), returnTaint)
          return

        case 'VariableDeclaration':
          for (const decl of stmt.declarations) {
            if (
              decl.id.type === 'ArrayPattern' &&
              decl.init?.type === 'CallExpression' &&
              decl.init.callee.type === 'Identifier'
            ) {
              const hook = lookupTarget(scope, decl.init.callee.name)
              const [value, setter] = decl.id.elements
              if (
                hook?.kind === 'reactHook' &&
                hook.name === 'useState' &&
                value?.type === 'Identifier' &&
                setter?.type === 'Identifier'
              ) {
                const state = getOrCreateTaint(scope, value.name)
                scope.targets.set(setter.name, { kind: 'stateSetter', state })
                const initial = decl.init.arguments[0]
                if (initial) {
                  const raw =
                    initial.type === 'SpreadElement' ? initial.argument : initial
                  const taint =
                    raw.type === 'ArrowFunctionExpression' ||
                    raw.type === 'FunctionExpression'
                      ? passTaintToCallbackExpr(raw, scope, [], 'useState')
                      : evalExpr(raw, scope)
                  mergeTaint(state, taint)
                }
                continue
              }
            }
            if (decl.id.type === 'Identifier' && decl.init) {
              if (
                decl.init.type === 'FunctionExpression' ||
                decl.init.type === 'ArrowFunctionExpression'
              ) {
                scope.targets.set(decl.id.name, { kind: 'localFn', fn: decl.init })
              } else if (
                decl.init.type === 'CallExpression' &&
                decl.init.callee.type === 'Identifier' &&
                decl.init.arguments[0]
              ) {
                const initCallee = lookupTarget(scope, decl.init.callee.name)
                const first = decl.init.arguments[0]
                if (initCallee?.kind === 'reactHook') {
                  if (
                    initCallee.name === 'useCallback' &&
                    (first.type === 'FunctionExpression' ||
                      first.type === 'ArrowFunctionExpression')
                  )
                    scope.targets.set(decl.id.name, { kind: 'localFn', fn: first })
                  if (initCallee.name === 'useRef' && isForwardedNativeHandleProp(first))
                    scope.targets.set(decl.id.name, { kind: 'nativeHandleRef' })
                }
              }
              if (isProvablyNumeric(decl.init, scope)) scope.numericVars.add(decl.id.name)
            }
            if (decl.init) {
              const initTaint = evalExpr(decl.init, scope)
              if (initTaint.size) bindPattern(decl.id, initTaint, scope)
            }
          }
          return

        case 'FunctionDeclaration':
          evalFunction(stmt, scope)
          return

        case 'ClassDeclaration': {
          const extendsSdk =
            stmt.superClass?.type === 'Identifier' &&
            (lookupTarget(scope, stmt.superClass.name)?.kind === 'runtimeHelper' ||
              (lookupTaint(scope, stmt.superClass.name)?.size ?? 0) > 0)
          const classScope = makeScope(scope)
          if (extendsSdk) addAtom(getOrCreateTaint(classScope, 'this'), TAINT_HANDLE)
          for (const item of stmt.body.body) {
            if (
              item.type === 'MethodDefinition' &&
              item.value.type === 'FunctionExpression'
            )
              evalFunction(item.value, classScope)
            else if (item.type === 'PropertyDefinition' && item.value)
              evalExpr(item.value, classScope)
          }
          return
        }

        case 'ReturnStatement':
          if (stmt.argument) {
            const t = evalExpr(stmt.argument, scope)
            if (returnTaint && mergeTaint(returnTaint, t)) notifyImporters()
          }
          return

        case 'ThrowStatement':
          evalExpr(stmt.argument, scope)
          return

        case 'IfStatement': {
          evalExpr(stmt.test, scope)
          const trueScope = withNarrowedPrimitives(scope, narrowedPrimitives(stmt.test))
          evalStmt(stmt.consequent, trueScope, returnTaint)
          if (stmt.alternate) evalStmt(stmt.alternate, scope, returnTaint)
          return
        }

        case 'SwitchStatement':
          evalExpr(stmt.discriminant, scope)
          for (const c of stmt.cases) {
            if (c.test) evalExpr(c.test, scope)
            for (const s of c.consequent) evalStmt(s, scope, returnTaint)
          }
          return

        case 'WhileStatement':
        case 'DoWhileStatement':
          evalExpr(stmt.test, scope)
          evalStmt(stmt.body, scope, returnTaint)
          return

        case 'ForStatement': {
          const loopScope = makeScope(scope)
          if (stmt.init) {
            if (stmt.init.type === 'VariableDeclaration')
              evalStmt(stmt.init, loopScope, returnTaint)
            else evalExpr(stmt.init, loopScope)
          }
          if (stmt.test) evalExpr(stmt.test, loopScope)
          if (stmt.update) evalExpr(stmt.update, loopScope)
          evalStmt(stmt.body, loopScope, returnTaint)
          return
        }

        case 'ForOfStatement': {
          const loopScope = makeScope(scope)
          const rightTaint = evalExpr(stmt.right, scope)
          const elemTaint: Taint = rightTaint.size ? new Set([TAINT_HANDLE]) : new Set()
          if (stmt.left.type === 'VariableDeclaration') {
            for (const d of stmt.left.declarations)
              bindPattern(d.id, elemTaint, loopScope)
          } else {
            bindPattern(stmt.left, elemTaint, loopScope)
          }
          evalStmt(stmt.body, loopScope, returnTaint)
          return
        }

        case 'ForInStatement': {
          const loopScope = makeScope(scope)
          const rightTaint = evalExpr(stmt.right, scope)
          if (isHandleLike(rightTaint)) {
            bail(`for..in over SDK handle/facade in ${mod.module.id}`)
            return
          }
          evalStmt(stmt.body, loopScope, returnTaint)
          return
        }

        case 'TryStatement':
          evalBlock(stmt.block.body, makeScope(scope), returnTaint)
          if (stmt.handler) {
            const catchScope = makeScope(scope)
            if (stmt.handler.param) bindPattern(stmt.handler.param, new Set(), catchScope)
            evalBlock(stmt.handler.body.body, catchScope, returnTaint)
          }
          if (stmt.finalizer)
            evalBlock(stmt.finalizer.body, makeScope(scope), returnTaint)
          return

        case 'LabeledStatement':
          evalStmt(stmt.body, scope, returnTaint)
          return

        default:
          return
      }
    }

    const unwrapExpr = (node: Node): Node => {
      let cur = node
      while (
        cur.type === 'TSAsExpression' ||
        cur.type === 'TSSatisfiesExpression' ||
        cur.type === 'TSNonNullExpression' ||
        cur.type === 'TSTypeAssertion' ||
        cur.type === 'ParenthesizedExpression'
      ) {
        cur = cur.expression
      }
      return cur
    }

    const evalExpr = (expr: Node | null | undefined, scope: Scope): Taint => {
      if (!expr || bailedOut) return new Set()
      switch (expr.type) {
        case 'Identifier':
          return new Set(lookupTaint(scope, expr.name) ?? [])

        case 'ThisExpression':
        case 'Super':
          return new Set(lookupTaint(scope, 'this') ?? [])

        case 'TaggedTemplateExpression': {
          const exprTaints = expr.quasi.expressions.map((e) => evalExpr(e, scope))
          const tagTaint = evalExpr(expr.tag, scope)
          if (tagTaint.size) return new Set([TAINT_HANDLE])
          if (exprTaints.some((t) => t.size > 0))
            bail(`tainted SDK value in tagged template in ${mod.module.id}`)
          return new Set()
        }

        case 'Literal':
        case 'TemplateLiteral':
          if (expr.type === 'TemplateLiteral') {
            for (const e of expr.expressions) evalExpr(e, scope)
          }
          return new Set()

        case 'TSAsExpression':
        case 'TSSatisfiesExpression':
        case 'TSNonNullExpression':
        case 'TSTypeAssertion':
        case 'ParenthesizedExpression':
        case 'ChainExpression':
          return evalExpr(expr.expression, scope)

        case 'AwaitExpression':
        case 'YieldExpression':
          return evalExpr(expr.argument, scope)

        case 'ImportExpression': {
          const spec = stringLiteral(expr.source)
          if (spec) {
            const depId = mod.module.dependencies[spec]
            if (depId && facadeById.has(depId)) {
              return new Set([nsTaint(facadeById.get(depId)!.framework)])
            }
          }
          return new Set()
        }

        case 'FunctionExpression':
        case 'ArrowFunctionExpression':
          evalFunction(expr, scope)
          return new Set()

        case 'UnaryExpression': {
          const argTaint = evalExpr(expr.argument, scope)
          if (expr.operator === 'delete' && isHandleLike(argTaint))
            bail(`delete on SDK handle/facade in ${mod.module.id}`)
          return new Set()
        }

        case 'UpdateExpression':
          evalExpr(expr.argument, scope)
          return new Set()

        case 'BinaryExpression': {
          const left = evalExpr(expr.left, scope)
          const right = evalExpr(expr.right, scope)
          if (expr.operator === 'in' && isHandleLike(right)) {
            const key = stringLiteral(expr.left)
            if (key) readPropertyTaint(right, key)
            else bail(`dynamic 'in' check on SDK handle/facade in ${mod.module.id}`)
          }
          void left
          return new Set()
        }

        case 'LogicalExpression': {
          const left = evalExpr(expr.left, scope)
          const rightScope =
            expr.operator === '&&'
              ? withNarrowedPrimitives(scope, narrowedPrimitives(expr.left))
              : scope
          const right = evalExpr(expr.right, rightScope)
          const out = new Set(left)
          mergeTaint(out, right)
          return out
        }

        case 'ConditionalExpression': {
          evalExpr(expr.test, scope)
          const trueScope = withNarrowedPrimitives(scope, narrowedPrimitives(expr.test))
          const out = new Set(evalExpr(expr.consequent, trueScope))
          mergeTaint(out, evalExpr(expr.alternate, scope))
          return out
        }

        case 'SequenceExpression': {
          let last: Taint = new Set()
          for (const e of expr.expressions) last = evalExpr(e, scope)
          return last
        }

        case 'AssignmentExpression': {
          const rightTaint = evalExpr(expr.right, scope)
          if (expr.left.type === 'Identifier') {
            if (rightTaint.size)
              mergeTaint(getOrCreateTaint(scope, expr.left.name), rightTaint)
          } else if (expr.left.type === 'MemberExpression') {
            const objTaint = evalExpr(expr.left.object, scope)
            if (expr.left.computed) evalExpr(expr.left.property, scope)
            const targetObj = unwrapExpr(expr.left.object)
            if (
              rightTaint.size &&
              targetObj.type === 'Identifier' &&
              (targetObj.name === 'globalThis' ||
                targetObj.name === 'window' ||
                targetObj.name === 'self')
            ) {
              bail(`SDK value assigned to global in ${mod.module.id}`)
            }
            if (isHandleLike(objTaint)) {
              const key = propKeyName(expr.left.property, expr.left.computed)
              if (key) {
                readPropertyTaint(objTaint, key)
                taintCallbacksInArg(expr.right, scope)
              } else {
                bail(`computed property write on SDK handle/facade in ${mod.module.id}`)
              }
            } else if (rightTaint.size && expr.left.object.type === 'Identifier') {
              // e.g. ref.current = handle -> ref becomes a container
              addAtom(getOrCreateTaint(scope, expr.left.object.name), TAINT_CONTAINER)
            }
          } else if (rightTaint.size) {
            bindPattern(expr.left, rightTaint, scope)
          }
          return rightTaint
        }

        case 'MemberExpression': {
          const objTaint = evalExpr(expr.object, scope)
          if (!objTaint.size) {
            if (expr.computed) evalExpr(expr.property, scope)
            return new Set()
          }
          if (!expr.computed) {
            const name = propKeyName(expr.property, false)
            if (!name) return new Set()
            return readPropertyTaint(objTaint, name)
          }
          const litKey = stringLiteral(expr.property)
          if (litKey !== undefined) return readPropertyTaint(objTaint, litKey)
          evalExpr(expr.property, scope)
          if (!isHandleLike(objTaint)) {
            // plain JS container (array/object) holding tainted values
            return new Set([TAINT_HANDLE])
          }
          if (
            isProvablyNumeric(expr.property, scope) &&
            ![...objTaint].some((a) => a.startsWith('ns:') || a.startsWith('exp:'))
          ) {
            // numeric indexing on array returned by Swift (e.g. scenes[0], windows[i])
            return new Set([TAINT_HANDLE])
          }
          bail(`computed property access on tainted SDK value in ${mod.module.id}`)
          return new Set()
        }

        case 'ArrayExpression': {
          let hasTaint = false
          for (const el of expr.elements) {
            if (!el) continue
            const t = evalExpr(el.type === 'SpreadElement' ? el.argument : el, scope)
            if (t.size) hasTaint = true
          }
          return hasTaint ? new Set([TAINT_CONTAINER]) : new Set()
        }

        case 'ObjectExpression': {
          let hasTaint = false
          for (const prop of expr.properties) {
            if (prop.type === 'SpreadElement') {
              const t = evalExpr(prop.argument, scope)
              if (isHandleLike(t)) {
                bail(`object spread on SDK handle/facade in ${mod.module.id}`)
                return new Set()
              }
              if (t.size) hasTaint = true
            } else if (prop.type === 'Property') {
              if (prop.computed) evalExpr(prop.key, scope)
              const keyName = propKeyName(prop.key, prop.computed)
              if (receivesNativeHandle(keyName)) {
                passTaintToCallbackExpr(
                  prop.value,
                  scope,
                  [new Set([TAINT_HANDLE, TAINT_CONTAINER])],
                  `${keyName} property`,
                )
                continue
              }
              const t = evalExpr(prop.value, scope)
              if (t.size) hasTaint = true
            }
          }
          return hasTaint ? new Set([TAINT_CONTAINER]) : new Set()
        }

        case 'JSXElement': {
          const tag = expr.openingElement.name
          const component = tag.type === 'JSXIdentifier' && lookupTarget(scope, tag.name)
          const uikitContent =
            (component &&
              component.kind === 'importedFn' &&
              component.moduleId === uikitContentModule &&
              component.exportName === 'UIKitContent') ||
            (tag.type === 'JSXMemberExpression' &&
              tag.property.type === 'JSXIdentifier' &&
              tag.property.name === 'UIKitContent')
          for (const attr of expr.openingElement.attributes) {
            if (attr.type === 'JSXAttribute') {
              const attrName =
                attr.name.type === 'JSXIdentifier' ? attr.name.name : undefined
              if (
                receivesNativeHandle(attrName) &&
                attr.value?.type === 'JSXExpressionContainer'
              ) {
                passTaintToCallbackExpr(
                  attr.value.expression,
                  scope,
                  [new Set([TAINT_HANDLE, TAINT_CONTAINER])],
                  `${attrName} JSX attribute`,
                )
              } else if (attr.value?.type === 'JSXExpressionContainer') {
                evalExpr(attr.value.expression, scope)
              }
            } else if (attr.type === 'JSXSpreadAttribute') {
              if (uikitContent)
                bail(`unresolved UIKit content callback in ${mod.module.id}`)
              evalExpr(attr.argument, scope)
            }
          }
          for (const child of expr.children) {
            if (child.type === 'JSXElement' || child.type === 'JSXFragment')
              evalExpr(child, scope)
            else if (child.type === 'JSXExpressionContainer')
              evalExpr(child.expression, scope)
          }
          return new Set()
        }

        case 'JSXFragment':
          for (const child of expr.children) {
            if (child.type === 'JSXElement' || child.type === 'JSXFragment')
              evalExpr(child, scope)
            else if (child.type === 'JSXExpressionContainer')
              evalExpr(child.expression, scope)
          }
          return new Set()

        case 'NewExpression': {
          if (
            expr.callee.type === 'Identifier' &&
            expr.callee.name === 'Promise' &&
            expr.arguments[0] &&
            (expr.arguments[0].type === 'FunctionExpression' ||
              expr.arguments[0].type === 'ArrowFunctionExpression')
          ) {
            const execFn = expr.arguments[0]
            const resolvedTaint: Taint = new Set()
            const rejectTaint: Taint = new Set()
            let fnScope = mod.fnScopes.get(execFn)
            if (!fnScope) {
              fnScope = makeScope(scope)
              mod.fnScopes.set(execFn, fnScope)
            }
            const p0 = execFn.params[0]
            const p1 = execFn.params[1]
            if (p0?.type === 'Identifier')
              fnScope.targets.set(p0.name, { kind: 'promiseSink', sink: resolvedTaint })
            if (p1?.type === 'Identifier')
              fnScope.targets.set(p1.name, { kind: 'promiseSink', sink: rejectTaint })
            evalFunction(execFn, scope)
            return resolvedTaint
          }
          const argTaints = expr.arguments.map((a) =>
            evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
          )
          const calleeTaint = evalExpr(expr.callee, scope)
          if (calleeTaint.size) return new Set([TAINT_HANDLE])
          if (
            expr.callee.type === 'Identifier' &&
            (expr.callee.name === 'Promise' ||
              expr.callee.name === 'Map' ||
              expr.callee.name === 'Set' ||
              expr.callee.name === 'WeakMap' ||
              expr.callee.name === 'WeakSet' ||
              expr.callee.name === 'Array')
          ) {
            return argTaints.some((t) => t.size > 0)
              ? new Set([TAINT_CONTAINER])
              : new Set()
          }
          if (argTaints.some((t) => t.size > 0)) {
            if (
              expr.callee.type === 'Identifier' &&
              safeGlobalCalls.has(expr.callee.name)
            )
              return new Set()
            bail(`new ${expr.callee.type} with tainted SDK arg in ${mod.module.id}`)
          }
          return new Set()
        }

        case 'CallExpression': {
          return evalCall(expr, scope)
        }

        default:
          return new Set()
      }
    }

    const evalCall = (expr: Node & { type: 'CallExpression' }, scope: Scope): Taint => {
      const callee = expr.callee

      // 1. Method calls: obj.method(...)
      if (
        callee.type === 'MemberExpression' &&
        !callee.computed &&
        callee.property.type === 'Identifier'
      ) {
        const methodName = callee.property.name

        // Reflect.* checks
        if (callee.object.type === 'Identifier' && callee.object.name === 'Reflect') {
          const argTaints = expr.arguments.map((a) =>
            evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
          )
          const targetTaint = argTaints[0] ?? new Set()
          if (isHandleLike(targetTaint) && unsafeReflectMethods.has(methodName)) {
            if (
              (methodName === 'get' ||
                methodName === 'set' ||
                methodName === 'has' ||
                methodName === 'getOwnPropertyDescriptor') &&
              expr.arguments[1]
            ) {
              const litKey = stringLiteral(expr.arguments[1])
              if (litKey !== undefined) {
                return readPropertyTaint(targetTaint, litKey)
              }
            }
            bail(`Reflect.${methodName} on tainted SDK value in ${mod.module.id}`)
          }
          return targetTaint.size ? new Set([TAINT_HANDLE]) : new Set()
        }

        // Object.* checks
        if (callee.object.type === 'Identifier' && callee.object.name === 'Object') {
          const argTaints = expr.arguments.map((a) =>
            evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
          )
          // sdk members live on wrapper prototypes, so an own-property check reaches none
          if (methodName === 'hasOwn') return new Set()
          if (
            (unsafeObjectMethods.has(methodName) ||
              methodName === 'keys' ||
              methodName === 'values' ||
              methodName === 'entries') &&
            argTaints.some((t) => isHandleLike(t))
          ) {
            bail(`Object.${methodName} on tainted SDK value in ${mod.module.id}`)
            return new Set()
          }
          if (methodName === 'assign') {
            if (argTaints.slice(1).some((t) => isHandleLike(t))) {
              bail(`Object.assign from tainted SDK value in ${mod.module.id}`)
              return new Set()
            }
            if (argTaints.some((t) => t.size > 0)) return new Set([TAINT_CONTAINER])
            return new Set()
          }
          if (safeObjectMethods.has(methodName)) {
            if (methodName === 'keys' || methodName === 'is' || methodName === 'hasOwn')
              return new Set()
            return argTaints.some((t) => t.size > 0)
              ? new Set([TAINT_CONTAINER])
              : new Set()
          }
        }

        // RegExp literal: /.../.test(x) or /.../.exec(x)
        if (
          callee.object.type === 'Literal' &&
          'regex' in callee.object &&
          (methodName === 'test' || methodName === 'exec')
        ) {
          for (const a of expr.arguments)
            evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
          return new Set()
        }

        // Array.* / Promise.* / console.* / Math.* / JSON.*
        if (callee.object.type === 'Identifier') {
          const base = callee.object.name
          if (
            base === 'console' ||
            base === 'Math' ||
            (base === 'Number' && safeNumberMethods.has(methodName))
          ) {
            for (const a of expr.arguments)
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
            return new Set()
          }
          if (
            base === 'JSON' &&
            methodName === 'stringify' &&
            expr.arguments.length === 1
          ) {
            const value = expr.arguments[0]!
            if (
              evalExpr(value.type === 'SpreadElement' ? value.argument : value, scope)
                .size
            )
              usedInstanceMembers.add('toJSON')
            return new Set()
          }
          if (base === 'Array' && safeArrayMethods.has(methodName)) {
            const argTaints = expr.arguments.map((a) =>
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
            )
            if (methodName === 'isArray') return new Set()
            return argTaints.some((t) => t.size > 0)
              ? new Set([TAINT_CONTAINER])
              : new Set()
          }
          if (base === 'Promise' && safePromiseMethods.has(methodName)) {
            const argTaints = expr.arguments.map((a) =>
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
            )
            if (methodName === 'resolve' && argTaints[0]?.size) return argTaints[0]
            return argTaints.some((t) => t.size > 0)
              ? new Set([TAINT_CONTAINER])
              : new Set()
          }
        }

        const objTaint = evalExpr(callee.object, scope)

        // Promise .then/.catch/.finally on tainted expression
        if (
          objTaint.size &&
          (methodName === 'then' || methodName === 'catch' || methodName === 'finally')
        ) {
          if (methodName === 'then') {
            const onFulfilled = expr.arguments[0]
            const onRejected = expr.arguments[1]
            let res: Taint = new Set()
            if (onFulfilled) {
              res = passTaintToCallbackExpr(onFulfilled, scope, [objTaint], '.then')
            } else {
              res = new Set(objTaint)
            }
            if (onRejected) {
              passTaintToCallbackExpr(
                onRejected,
                scope,
                [new Set([TAINT_HANDLE])],
                '.then reject',
              )
            }
            return res
          }
          if (methodName === 'catch' && expr.arguments[0]) {
            const res = passTaintToCallbackExpr(
              expr.arguments[0],
              scope,
              [new Set([TAINT_HANDLE])],
              '.catch',
            )
            mergeTaint(res, objTaint)
            return res
          }
          if (methodName === 'finally' && expr.arguments[0]) {
            evalExpr(expr.arguments[0], scope)
          }
          return objTaint
        }

        const iterResult = containerIterationMethods.get(methodName)
        const mapsValues = methodName === 'map' || methodName === 'flatMap'
        if (iterResult && expr.arguments[0] && (objTaint.size || mapsValues)) {
          const cbRet = passTaintToCallbackExpr(
            expr.arguments[0],
            scope,
            objTaint.size ? [new Set([TAINT_HANDLE])] : [],
            `.${methodName}`,
          )
          if (isHandleLike(objTaint)) usedInstanceMembers.add(methodName)
          if (iterResult === 'none') return new Set()
          if (mapsValues) return cbRet.size ? new Set([TAINT_CONTAINER]) : new Set()
          return new Set([iterResult === 'container' ? TAINT_CONTAINER : TAINT_HANDLE])
        }

        // General method call on tainted receiver (e.g. Bundle.main.object(...), view.setAlwaysBounceVertical(...))
        if (objTaint.size) {
          const methodTaint = readPropertyTaint(objTaint, methodName)
          for (const arg of expr.arguments) {
            const raw = arg.type === 'SpreadElement' ? arg.argument : arg
            evalExpr(raw, scope)
            taintCallbacksInArg(raw, scope)
          }
          return methodTaint
        }

        // Receiver is NOT tainted; check if any argument is tainted (e.g. map.set(k, handle), arr.push(handle))
        const argTaints = expr.arguments.map((a) =>
          evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
        )
        if (argTaints.some((t) => t.size > 0)) {
          if (
            methodName === 'current' &&
            callee.object.type === 'Identifier' &&
            lookupTarget(scope, callee.object.name)?.kind === 'nativeHandleRef'
          )
            return new Set()
          // Common container mutations: arr.push(h), set.add(h), map.set(k, h)
          if (
            callee.object.type === 'Identifier' &&
            (methodName === 'push' ||
              methodName === 'unshift' ||
              methodName === 'add' ||
              methodName === 'set')
          ) {
            addAtom(getOrCreateTaint(scope, callee.object.name), TAINT_CONTAINER)
            return new Set()
          }
          // Common primitive-returning / safe string/array methods if called on non-tainted receiver
          if (
            methodName === 'get' ||
            methodName === 'has' ||
            methodName === 'delete' ||
            methodName === 'includes' ||
            methodName === 'startsWith' ||
            methodName === 'endsWith' ||
            methodName === 'indexOf' ||
            (methodName === 'decode' &&
              callee.object.type === 'NewExpression' &&
              callee.object.callee.type === 'Identifier' &&
              callee.object.callee.name === 'TextDecoder')
          ) {
            return new Set()
          }
          // an imported factory may still propagate a handle to the receiver.
          unresolvedMethods.set(
            mod.module.id,
            `tainted SDK value passed to unknown method .${methodName}() in ${mod.module.id}`,
          )
        }
        return new Set()
      }

      // 2. Direct identifier calls: fn(...)
      if (callee.type === 'Identifier') {
        const name = callee.name
        if (name === 'require') {
          const spec = stringLiteral(expr.arguments[0])
          if (spec) {
            const depId = mod.module.dependencies[spec]
            if (depId && facadeById.has(depId))
              return new Set([nsTaint(facadeById.get(depId)!.framework)])
            if (depId && sdkRuntimeFiles.has(depId))
              bail(`require of sdk runtime in ${mod.module.id}`)
          }
          return new Set()
        }
        const target = lookupTarget(scope, name)

        if (target?.kind === 'runtimeHelper') {
          if (target.name === 'callSDK' || target.name === 'callSDKAsync') {
            for (const a of expr.arguments)
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
            return new Set([TAINT_HANDLE])
          }
          if (target.name === 'borrowSDKHandle') {
            for (const a of expr.arguments)
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
            return new Set([TAINT_HANDLE])
          }
          if (target.name === 'callSDKMethodAsync') {
            for (const a of expr.arguments) {
              const raw = a.type === 'SpreadElement' ? a.argument : a
              evalExpr(raw, scope)
              taintCallbacksInArg(raw, scope)
            }
            const method = stringLiteral(expr.arguments[1])
            if (method) usedInstanceMembers.add(method)
            else bail(`dynamic callSDKMethodAsync method name in ${mod.module.id}`)
            return new Set([TAINT_HANDLE])
          }
          if (target.name === 'observeSDKProperty' || target.name === 'useSDKProperty') {
            for (const a of expr.arguments)
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
            const prop = stringLiteral(expr.arguments[1])
            if (prop) usedInstanceMembers.add(prop)
            else bail(`dynamic ${target.name} property name in ${mod.module.id}`)
            if (target.name === 'observeSDKProperty' && expr.arguments[2]) {
              passTaintToCallbackExpr(
                expr.arguments[2],
                scope,
                [new Set([TAINT_HANDLE])],
                'observeSDKProperty',
              )
            }
            return target.name === 'useSDKProperty'
              ? new Set([TAINT_CONTAINER])
              : new Set()
          }
          if (target.name === 'useSDKSequence' || target.name === 'subscribeSDK') {
            for (const a of expr.arguments)
              evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
            if (target.name === 'subscribeSDK' && expr.arguments[1]) {
              passTaintToCallbackExpr(
                expr.arguments[1],
                scope,
                [new Set([TAINT_HANDLE])],
                'subscribeSDK',
              )
            }
            return target.name === 'useSDKSequence'
              ? new Set([TAINT_CONTAINER])
              : new Set()
          }
        }

        if (target?.kind === 'nativeHandleHook') {
          for (const a of expr.arguments)
            evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope)
          if (
            (target.name === 'useNativeHandle' ||
              target.name === 'useNativeHandles' ||
              target.name === 'useNativeHandleLease') &&
            expr.arguments[1]
          ) {
            passTaintToCallbackExpr(
              expr.arguments[1],
              scope,
              [new Set([TAINT_HANDLE, TAINT_CONTAINER])],
              target.name,
            )
          }
          if (target.name === 'borrowScreenHandles') return new Set([TAINT_CONTAINER])
          return new Set()
        }

        if (target?.kind === 'reactHook') {
          const argTaints = expr.arguments.map((a) =>
            evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
          )
          if (target.name === 'useRef' || target.name === 'useState') {
            return argTaints[0]?.size ? new Set([TAINT_CONTAINER]) : new Set()
          }
          if (target.name === 'useMemo' && expr.arguments[0]) {
            const fnArg = expr.arguments[0]
            if (
              fnArg.type === 'FunctionExpression' ||
              fnArg.type === 'ArrowFunctionExpression'
            )
              return new Set(mod.fnReturnTaints.get(fnArg) ?? [])
            return new Set()
          }
          if (target.name === 'useSyncExternalStore' && expr.arguments[1]) {
            const snapArg = expr.arguments[1]
            if (
              snapArg.type === 'FunctionExpression' ||
              snapArg.type === 'ArrowFunctionExpression'
            )
              return new Set(mod.fnReturnTaints.get(snapArg) ?? [])
            if (snapArg.type === 'Identifier') {
              const t = lookupTarget(scope, snapArg.name)
              if (t?.kind === 'localFn')
                return new Set(mod.fnReturnTaints.get(t.fn) ?? [])
            }
            return argTaints[1]?.size ? new Set([TAINT_CONTAINER]) : new Set()
          }
          return new Set()
        }

        const calleeTaint = lookupTaint(scope, name)
        if (calleeTaint?.size) {
          for (const a of expr.arguments) {
            const raw = a.type === 'SpreadElement' ? a.argument : a
            evalExpr(raw, scope)
            taintCallbacksInArg(raw, scope)
          }
          return new Set([TAINT_HANDLE])
        }

        const argTaints = expr.arguments.map((a) =>
          evalExpr(a.type === 'SpreadElement' ? a.argument : a, scope),
        )
        const hasTaintedArg = argTaints.some((t) => t.size > 0)

        if (target?.kind === 'promiseSink') {
          for (const t of argTaints) mergeTaint(target.sink, t)
          return new Set()
        }
        if (target?.kind === 'stateSetter') {
          const update = expr.arguments[0]
          const taint =
            update?.type === 'ArrowFunctionExpression' ||
            update?.type === 'FunctionExpression'
              ? passTaintToCallbackExpr(update, scope, [target.state], 'useState setter')
              : argTaints[0]
          if (taint && mergeTaint(target.state, taint)) enqueue(mod.module.id)
          return new Set()
        }

        if (target?.kind === 'fnParam') {
          const passed: Taint = new Set()
          for (const t of argTaints) mergeTaint(passed, t)
          if (passed.size) {
            const byIndex = paramCallTaints.get(target.fn) ?? new Map<number, Taint>()
            paramCallTaints.set(target.fn, byIndex)
            const pending = byIndex.get(target.index) ?? new Set<string>()
            byIndex.set(target.index, pending)
            mergeTaint(pending, passed)
          }
          const returned: Taint = new Set()
          for (const callback of paramCallbacks.get(target.fn)?.get(target.index) ?? []) {
            if (passed.size) taintAllFnParams(callback.mod, callback.fn, passed)
            mergeTaint(
              returned,
              callback.mod.fnReturnTaints.get(callback.fn) ?? new Set(),
            )
          }
          return returned
        }

        if (target?.kind === 'localFn') {
          bindCallbackArgs(target.fn, expr.arguments, scope)
          if (hasTaintedArg) {
            for (let i = 0; i < argTaints.length; i++)
              propagateArgToFn(mod, target.fn, i, argTaints[i]!)
            evalFunction(target.fn, mod.rootScope)
          }
          return new Set(mod.fnReturnTaints.get(target.fn) ?? [])
        }

        if (target?.kind === 'importedFn') {
          const resolved = resolveExportedFn(target.moduleId, target.exportName)
          if (resolved) {
            bindCallbackArgs(resolved.fn, expr.arguments, scope)
            if (hasTaintedArg) {
              for (let i = 0; i < argTaints.length; i++)
                propagateArgToFn(resolved.mod, resolved.fn, i, argTaints[i]!)
            }
            return new Set(resolved.mod.fnReturnTaints.get(resolved.fn) ?? [])
          }
          if (hasTaintedArg) {
            bail(
              `tainted SDK value passed to unresolved import ${name} in ${mod.module.id}`,
            )
          }
          return new Set()
        }

        if (hasTaintedArg) {
          if (safeGlobalCalls.has(name)) return new Set()
          bail(`tainted SDK value passed to unknown function ${name} in ${mod.module.id}`)
        }
        return new Set()
      }

      // 3. Any other callee expression (e.g. getFn()(...), obj[k](...))
      const calleeTaint = evalExpr(callee, scope)
      const argTaints = expr.arguments.map((a) => {
        const raw = a.type === 'SpreadElement' ? a.argument : a
        const t = evalExpr(raw, scope)
        if (calleeTaint.size) taintCallbacksInArg(raw, scope)
        return t
      })
      if (calleeTaint.size) return new Set([TAINT_HANDLE])
      if (argTaints.some((t) => t.size > 0)) {
        bail(`tainted SDK value passed to dynamic callee in ${mod.module.id}`)
      }
      return new Set()
    }

    // Evaluate module body
    evalBlock(mod.program.body, mod.rootScope, null)

    // Sync local export taints and notify importers if any changed
    for (const [exported, local] of mod.localExports) {
      const localTaint = mod.rootScope.taints.get(local)
      if (localTaint?.size) {
        const exp = mod.exportTaints.get(exported) ?? new Set()
        mod.exportTaints.set(exported, exp)
        if (mergeTaint(exp, localTaint)) notifyImporters()
      }
    }
    for (const [exported, re] of mod.reExports) {
      const depTaint = resolveExportedTaint(re.sourceId, re.importedName)
      if (depTaint?.size) {
        const exp = mod.exportTaints.get(exported) ?? new Set()
        mod.exportTaints.set(exported, exp)
        if (mergeTaint(exp, depTaint)) notifyImporters()
      }
    }
  }

  let iterations = 0
  while (worklist.size > 0 && !bailedOut) {
    if (++iterations > 10_000) {
      bail('worklist iteration limit exceeded')
      break
    }
    const nextId = worklist.values().next().value!
    worklist.delete(nextId)
    const mod = getAnalyzed(nextId)
    if (!mod || bailedOut) break
    analyzeModuleFlow(mod)
  }
  const unresolved = unresolvedMethods.values().next().value
  if (unresolved && !retainFacade) bail(unresolved)

  const diagnostics: SdkSelectionDiagnostics = {
    bailedOut,
    bailoutReason,
    analyzedModules: analyzed.size,
    usedExports: Object.fromEntries(
      [...usedExports].map(([fw, set]) => [fw, [...set].sort()]),
    ),
    usedStaticMembers: Object.fromEntries(
      [...usedStaticMembers].map(([fw, byOwner]) => [
        fw,
        Object.fromEntries([...byOwner].map(([o, s]) => [o, [...s].sort()])),
      ]),
    ),
    usedInstanceMembers: [...usedInstanceMembers].sort(),
  }

  if (bailedOut) {
    return { selection: undefined, diagnostics }
  }

  // Phase 3: select only reachable facade entries & protocols per framework
  const entries = new Map<string, Set<number>>()
  const protocols = new Set<string>(directProtocols)

  for (const [fw, ids] of directLiteralEntries) {
    const target = entries.get(fw) ?? new Set<number>()
    for (const id of ids) target.add(id)
    entries.set(fw, target)
  }

  for (const [fw, facades] of facadesByFramework) {
    const selected = entries.get(fw) ?? new Set<number>()
    entries.set(fw, selected)

    const fwExports = usedExports.get(fw) ?? new Set<string>()
    const fwStatics = usedStaticMembers.get(fw) ?? new Map<string, Set<string>>()

    // Build superclass map across all facade modules for this framework so SubClass.staticProp keeps SuperClass.staticProp
    const superOf = new Map<string, string>()
    for (const facade of facades) {
      for (const [clsName, cls] of facade.classes) {
        if (cls.superName) superOf.set(clsName, cls.superName)
      }
    }
    const expandedStatics = new Map<string, Set<string>>()
    for (const [owner, members] of fwStatics) {
      let cur: string | undefined = owner
      const seen = new Set<string>()
      while (cur && !seen.has(cur)) {
        seen.add(cur)
        let target = expandedStatics.get(cur)
        if (!target) {
          target = new Set()
          expandedStatics.set(cur, target)
        }
        for (const m of members) target.add(m)
        cur = superOf.get(cur)
      }
    }

    for (const facade of facades) {
      for (const id of facade.fallbackIds) selected.add(id)
      for (const proto of facade.fallbackProtocols) protocols.add(proto)

      for (const [name, { ids, protocols: ps }] of facade.topExports) {
        if (!retainFacade && !fwExports.has(name)) continue
        for (const id of ids) selected.add(id)
        for (const p of ps) protocols.add(p)
      }

      for (const [name, members] of facade.valueObjects) {
        const ownerStatics = expandedStatics.get(name)
        for (const m of members) {
          if (
            retainFacade ||
            ownerStatics?.has(m.name) ||
            usedInstanceMembers.has(m.name)
          ) {
            for (const id of m.ids) selected.add(id)
            for (const p of m.protocols) protocols.add(p)
          }
        }
      }

      for (const [clsName, cls] of facade.classes) {
        const ownerStatics = expandedStatics.get(clsName)
        for (const m of cls.members) {
          const keep = m.isStatic
            ? Boolean(ownerStatics?.has(m.name))
            : usedInstanceMembers.has(m.name)
          if (retainFacade || keep) {
            for (const id of m.ids) selected.add(id)
            for (const p of m.protocols) protocols.add(p)
          }
        }
      }
    }
  }

  return { selection: { entries, protocols }, diagnostics }
}
