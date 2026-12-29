// emits the swift half of a framework's bindings: a table that calls each
// bridged symbol by number, and conformances that give the framework's enums,
// option sets and raw-value constants their javascript form. swift infers each
// argument's type from the call, so the table names types only to pick an
// overload.
import {
  Bridge,
  OBSERVABLE,
  cErrorOut,
  effectsOf,
  inUniverse,
  judge,
  outPointee,
  callbackOut,
  pickOf,
  unmanagedReturn,
  type DeclarationInfo,
  type Generics,
} from './bridge'
import { emitProtocols } from './emit-protocols'
import { sdkModuleImports, type Fragment, type Graph, type Symbol } from './graph'
import { assignEntryIds } from './identity'
import {
  functionOf,
  needsOutputConversion,
  outputValue,
  swiftPropertyType,
  swiftType,
} from './swiftEmission'
import { appleSdkTargets, frameworkFlag, type AppleSdkPlatform } from './target'
import {
  parameterDefaults,
  parameterType,
  parseType,
  typeText,
  type SwiftType,
} from './types'

export type Entry = {
  id: number
  key: string
  usr: string
  owner?: string
  name: string
  kind: 'init' | 'method' | 'static' | 'function' | 'get' | 'set' | 'subscript'
  isAsync: boolean
  main: boolean
  // an out parameter takes no argument; its written value comes back under its name
  // typeNames: a generic parameter's type the caller names, from these choices
  params: {
    label: string
    name: string
    type: SwiftType
    optional: boolean
    hasDefault: boolean
    out?: boolean
    inout?: boolean
    keyPaths?: string[]
    typeNames?: string[]
  }[]
  returns?: SwiftType
  // the concrete witness for each generic parameter and associated type.
  specialization?: Record<string, SwiftType>
  receiver?: SwiftType
  syncCallbacks?: boolean
  // how react observes this getter: key-value observing for an objective-c
  // property, observation tracking for a property of an Observable class
  observation?: 'kvo' | 'tracking'
  // frameworks the app must ask for before this entry compiles
  requires?: string[]
  swift: string
}

export type Skipped = { usr: string; path: string; reason: string }

export type ModuleOutput = {
  module: string
  entries: Entry[]
  skipped: Skipped[]
  // frameworks whose import and entries compile only into an app that asks for them
  gated: string[]
  swift: string
}

const text = (fragments: Fragment[] = []) => fragments.map((f) => f.spelling).join('')

// swift reserves few words after a dot or as an argument label; escape only those
const AFTER_DOT = new Set(['init', 'self', 'Self', 'Type', 'Protocol'])
const LABELS = new Set(['inout', 'var', 'let'])
const KEYWORDS = new Set([
  'associatedtype',
  'class',
  'deinit',
  'enum',
  'extension',
  'fileprivate',
  'func',
  'import',
  'init',
  'inout',
  'internal',
  'let',
  'open',
  'operator',
  'private',
  'protocol',
  'public',
  'rethrows',
  'static',
  'struct',
  'subscript',
  'typealias',
  'var',
  'break',
  'case',
  'continue',
  'default',
  'defer',
  'do',
  'else',
  'fallthrough',
  'for',
  'guard',
  'if',
  'in',
  'repeat',
  'return',
  'switch',
  'where',
  'while',
  'as',
  'Any',
  'catch',
  'false',
  'is',
  'nil',
  'super',
  'self',
  'Self',
  'throw',
  'throws',
  'true',
  'try',
  'Type',
  'Protocol',
])
const escape = (name: string, reserved: Set<string>) => {
  const bare = name.replace(/`/g, '')
  return reserved.has(bare) ? `\`${bare}\`` : bare
}
const quote = (name: string) => escape(name, KEYWORDS)
const member = (name: string) => escape(name, AFTER_DOT)
const label = (name: string) => escape(name, LABELS)

// `scanForPeripherals(withServices:options:)` -> base and labels
export function splitTitle(title: string) {
  const open = title.indexOf('(')
  if (open < 0) return { base: title, labels: [] }
  const inner = title.slice(open + 1, title.lastIndexOf(')'))
  return {
    base: title.slice(0, open),
    labels: inner ? inner.split(':').slice(0, -1) : [],
  }
}

function isVoid(fragments?: Fragment[]) {
  const t = text(fragments).trim()
  return !t || t === '()' || t === 'Void'
}

function swiftTypeText(fragments: Fragment[]) {
  return (
    text(fragments)
      .trim()
      .replace(/^@escaping\s*/, '')
      .replace(/\b(__owned|__shared|borrowing|consuming|sending)\s+/g, '')
      // an implicitly unwrapped optional is spelled as an optional outside a declaration
      .replace(/([\w\])>])!/g, '$1?')
      .trim()
  )
}

// the type fragments of a parameter, without its name
function parameterTypeFragments(fragments: Fragment[]): Fragment[] {
  const colon = fragments.findIndex((f) => f.kind === 'text' && f.spelling.includes(':'))
  const rest = colon < 0 ? fragments : fragments.slice(colon)
  const head = rest[0]
  const after =
    colon < 0 ? head.spelling : head.spelling.slice(head.spelling.indexOf(':') + 1)
  return [...(after.trim() ? [{ ...head, spelling: after }] : []), ...rest.slice(1)]
}

// a plain instance getter body, the only shape a key path can observe
function observedGetter(e: Entry) {
  return `let o: ${swiftType(e.receiver!)} = try c.receiver(); return c.out(${e.main ? 'await ' : ''}o.${member(e.name)})`
}

function usesObjcOpen(type: SwiftType, open: Set<string>): boolean {
  switch (type.k) {
    case 'named':
      return (
        (!type.args.length && open.has(type.name)) ||
        type.args.some((a) => usesObjcOpen(a, open))
      )
    case 'optional':
    case 'array':
    case 'variadic':
    case 'inout':
    case 'metatype':
    case 'existential':
      return usesObjcOpen(type.t, open)
    case 'dictionary':
      return usesObjcOpen(type.key, open) || usesObjcOpen(type.value, open)
    case 'tuple':
      return type.items.some((i) => usesObjcOpen(i.t, open))
    case 'function':
      return (
        type.params.some((p) => usesObjcOpen(p.t, open)) ||
        usesObjcOpen(type.result, open)
      )
    case 'composition':
      return type.items.some((i) => usesObjcOpen(i, open))
  }
}

function introducedOn(symbol: Symbol | undefined, platform: AppleSdkPlatform) {
  const version = symbol?.availability?.find(
    (a) => a.domain === appleSdkTargets[platform].domain,
  )?.introduced
  return version ? `${version.major}.${version.minor ?? 0}` : undefined
}

export function laterVersion(a: string | undefined, b: string | undefined) {
  if (!a) return b
  if (!b) return a
  const [am, an] = a.split('.').map(Number)
  const [bm, bn] = b.split('.').map(Number)
  return am > bm || (am === bm && an >= bn) ? a : b
}

const needsCheck = (version: string | undefined, platform: AppleSdkPlatform) =>
  !!version &&
  laterVersion(version, appleSdkTargets[platform].minimum) !==
    appleSdkTargets[platform].minimum

export function entryUsrs(entry: Omit<Entry, 'swift'>) {
  const types = [
    ...entry.params.map((p) => p.type),
    ...(entry.returns ? [entry.returns] : []),
    ...Object.values(entry.specialization ?? {}),
    ...(entry.receiver ? [entry.receiver] : []),
  ]
  return types.flatMap((type) => typeUsrs(type))
}

export function typeUsrs(type: SwiftType, out: string[] = []): string[] {
  switch (type.k) {
    case 'named':
      if (type.usr) out.push(type.usr)
      type.args.forEach((a) => typeUsrs(a, out))
      break
    case 'optional':
    case 'array':
    case 'variadic':
    case 'inout':
    case 'metatype':
      typeUsrs(type.t, out)
      break
    case 'existential':
      typeUsrs(type.t, out)
      break
    case 'dictionary':
      typeUsrs(type.key, out)
      typeUsrs(type.value, out)
      break
    case 'tuple':
      type.items.forEach((i) => typeUsrs(i.t, out))
      break
    case 'function':
      type.params.forEach((p) => typeUsrs(p.t, out))
      typeUsrs(type.result, out)
      break
    case 'composition':
      type.items.forEach((i) => typeUsrs(i, out))
      break
  }
  return out
}

function declarationText(symbol: Symbol) {
  return text(symbol.declarationFragments)
}

function isMainActor(symbol: Symbol | undefined) {
  return !!symbol && /@MainActor\b/.test(declarationText(symbol))
}

// `exclude` names entries (by key) and conformances (by type usr) the compiler
// rejected in an earlier pass, with its reason.
// `conformancesOnly` renders no table, for a framework whose values an app's
// tables pass but whose api the app does not call. `table` is the name the
// runtime finds the table by (the module by default); an app's tables carry
// their generation in it, so a facade never calls a table of another one.
export type EmitOptions = {
  conformancesOnly?: boolean
  omitConformances?: boolean
  table?: string
  nativeName?: string
  entryIds?: ReadonlySet<number>
  protocolUsrs?: ReadonlySet<string>
  unlinked?: ReadonlySet<string>
  // every module importing the framework brings into scope
  warm?: ReadonlySet<string>
}

// one objective-c selector may import as both a callback and an async method.
// distinct selectors can also import as the same async declaration.
export function bindingSymbols(symbols: readonly Symbol[], platform: AppleSdkPlatform) {
  const bindings = new Map<string, Symbol>()
  const completions = new Map<string, string>()
  const imports = new Map<string, string>()
  const deprecated = (symbol: Symbol) =>
    symbol.availability?.some(
      (a) =>
        a.isUnconditionallyDeprecated ||
        (a.domain === appleSdkTargets[platform].domain && a.deprecated),
    )
  for (const symbol of symbols) {
    const usr = symbol.identifier.precise
    const prior = bindings.get(usr)
    if (!prior) {
      bindings.set(usr, symbol)
      continue
    }
    if (!usr.startsWith('c:objc(') || !symbol.functionSignature) continue
    const asyncFirst = effectsOf(declarationText(prior)).isAsync
    if (asyncFirst === effectsOf(declarationText(symbol)).isAsync) continue
    const method = asyncFirst ? prior : symbol
    const handler = asyncFirst ? symbol : prior
    const signature = method.pathComponents.join('.') + ':' + declarationText(method)
    const other = imports.get(signature)
    if (other && other !== usr) {
      if (deprecated(bindings.get(other)!) && !deprecated(method)) {
        bindings.delete(other)
      } else {
        bindings.delete(usr)
        continue
      }
    }
    imports.set(signature, usr)
    bindings.set(usr, method)
    completions.set(usr, splitTitle(handler.pathComponents.at(-1)!).base)
  }
  return { bindings, completions }
}

export function emitModule(
  graph: Graph,
  bridge: Bridge,
  all: Map<string, Symbol>,
  exclude = new Map<string, string>(),
  { unlinked, ...options }: EmitOptions = {},
) {
  return moduleEmitter(graph, bridge, all, exclude, unlinked)(options)
}

// walks a framework once. each call of the result renders the entries it selects, so a
// framework split into many tables costs one walk
export function moduleEmitter(
  graph: Graph,
  bridge: Bridge,
  all: Map<string, Symbol>,
  exclude: Map<string, string>,
  unlinked?: ReadonlySet<string>,
) {
  const { platform } = graph
  const { domain } = appleSdkTargets[platform]
  const byUsr = new Map(graph.symbols.map((s) => [s.identifier.precise, s]))
  const ownerOf = new Map<string, string>()
  const requirements = new Set<string>()
  // swift overrides can expose the inherited type instead of the objective-c redeclaration.
  const overrides = new Set<string>()
  const members = new Map<string, string[]>()
  for (const rel of graph.relationships) {
    if (rel.kind === 'memberOf') {
      ownerOf.set(rel.source, rel.target)
      members.set(rel.target, [...(members.get(rel.target) ?? []), rel.source])
    }
    if (rel.kind === 'requirementOf' || rel.kind === 'optionalRequirementOf')
      requirements.add(rel.source)
    if (rel.kind === 'overrides') overrides.add(rel.source)
  }
  const entries: Entry[] = []
  const skipped: Skipped[] = []
  const conformances: string[] = []
  // entries bound inside an extension of their generic owner, by owner
  const opened = new Map<
    string,
    {
      info: DeclarationInfo
      value: boolean
      bodies: Map<Entry, { body: string; mutates: boolean }>
    }
  >()
  const moduleImports = sdkModuleImports(graph.module, platform)
  const imports = new Set(moduleImports)
  // type names each import supplies; generated swift often spells them unqualified
  const importedNames = new Map<string, Set<string>>()
  const importType = (ref: string) => {
    const info = bridge.index.get(ref)
    if (!info?.module) return
    imports.add(info.module)
    if (!importedNames.has(info.module)) importedNames.set(info.module, new Set())
    importedNames.get(info.module)!.add(info.path[0])
  }

  // members of a protocol extension can lack a memberOf relationship; their
  // path still names the owner
  const byPath = new Map<string, string>()
  for (const info of bridge.index.values()) {
    if (info.module === graph.module) byPath.set(info.path.join('.'), info.usr)
  }
  for (const symbol of graph.symbols) {
    const usr = symbol.identifier.precise
    if (!ownerOf.has(usr) && symbol.pathComponents.length > 1) {
      const owner = byPath.get(symbol.pathComponents.slice(0, -1).join('.'))
      if (owner) ownerOf.set(usr, owner)
    }
  }

  const typePaths = new Map(
    [...bridge.index.values()].map((info) => [
      `${info.module}.${info.path.join('.')}`,
      info,
    ]),
  )

  const lookup = (usr: string) => byUsr.get(usr) ?? all.get(usr)
  const availableFrom = (usr: string, types: SwiftType[]) => {
    let version: string | undefined
    for (let at: string | undefined = usr; at; at = ownerOf.get(at))
      version = laterVersion(version, introducedOn(lookup(at), platform))
    for (const type of types)
      for (const ref of typeUsrs(type))
        version = laterVersion(version, introducedOn(lookup(ref), platform))
    return version
  }
  const guarded = (version: string | undefined, body: string) =>
    needsCheck(version, platform)
      ? `guard #available(${domain} ${version}, *) else { throw OneSDKError.unsupported("this api before ${domain} ${version}") }; ${body}`
      : body

  // ancestors marked @MainActor make every member main-isolated. swift infers a
  // class's isolation from its superclass, so a subclass that does not spell
  // @MainActor (UIActivityViewController) is main-isolated through its chain
  const superclassOf = (usr: string) => {
    const info = bridge.index.get(usr)
    return info?.kind === 'class' ? info.superclass : undefined
  }
  const mainIsolated = (usr: string | undefined): boolean => {
    for (let at = usr; at; at = ownerOf.get(at)) {
      const seen = new Set<string>()
      for (
        let type: string | undefined = at;
        type && !seen.has(type);
        type = superclassOf(type)
      ) {
        seen.add(type)
        if (isMainActor(byUsr.get(type) ?? all.get(type))) return true
      }
    }
    return false
  }

  for (const [usr, symbol] of bindingSymbols(graph.symbols, platform).bindings) {
    if (!inUniverse(symbol, requirements, platform)) continue
    const kind = symbol.kind.identifier
    const path = symbol.pathComponents.join('.')
    const ownerUsr = ownerOf.get(usr)
    const ownerInfo = ownerUsr ? bridge.index.get(ownerUsr) : undefined
    const ownerSymbol = ownerUsr ? (byUsr.get(ownerUsr) ?? all.get(ownerUsr)) : undefined

    if (kind === 'swift.enum' || kind === 'swift.struct') {
      if (exclude.has(usr)) {
        skipped.push({ usr, path, reason: exclude.get(usr)! })
        continue
      }
      const conformance = emitConformance(
        symbol,
        bridge,
        members.get(usr) ?? [],
        byUsr,
        requirements,
        platform,
        availableFrom(usr, []),
        unlinked,
      )
      if (conformance) conformances.push(`// conformance ${usr}\n${conformance}`)
      continue
    }
    if (
      ![
        'swift.init',
        'swift.method',
        'swift.type.method',
        'swift.func',
        'swift.property',
        'swift.type.property',
        'swift.var',
        'swift.subscript',
      ].includes(kind)
    )
      continue
    const verdict = judge(bridge, symbol, ownerSymbol, platform)
    if (!verdict.covered) {
      skipped.push({ usr, path, reason: verdict.reason })
      continue
    }
    if ((ownerUsr && !ownerInfo) || (!ownerUsr && symbol.pathComponents.length > 1)) {
      skipped.push({ usr, path, reason: 'owner not in the sdk index' })
      continue
    }
    const generics = bridge.generics(symbol, ownerSymbol)
    const unresolved = [...generics.params].filter(
      (name) => !generics.resolved.has(name) && !generics.objcOpen.has(name),
    )
    const ownerParams = new Set(
      (ownerSymbol?.swiftGenerics?.parameters ?? []).map((p) => p.name),
    )
    const decl = declarationText(symbol)
    const isStatic =
      kind === 'swift.type.method' ||
      kind === 'swift.type.property' ||
      /\b(static|class)\s+(func|var|let|subscript)\b/.test(decl)
    const main = mainIsolated(usr)
    // an instance member of a generic type binds inside an extension of that
    // type, so one entry serves every specialization rather than only the
    // canonical witness. a member adding generic parameters or constraints
    // cannot, and one the compiler rejects there falls back to the witness.
    // objective-c extensions cannot access generic parameters, so those use
    // erasure instead.
    const ownerConstraints = ownerSymbol?.swiftGenerics?.constraints ?? []
    const openable =
      !!ownerUsr &&
      !!ownerInfo &&
      ownerParams.size > 0 &&
      ownerInfo.kind !== 'protocol' &&
      !isStatic &&
      !main &&
      !ownerUsr.startsWith('c:objc') &&
      [...generics.params].every((name) => ownerParams.has(name)) &&
      [
        ...(symbol.swiftGenerics?.constraints ?? []),
        ...(symbol.swiftExtension?.constraints ?? []),
      ].every((c) =>
        ownerConstraints.some((o) => JSON.stringify(o) === JSON.stringify(c)),
      ) &&
      !exclude.has(`open:${ownerUsr}`)
    const opens = (key: string) => openable && !exclude.has(`open:${key}`)
    // an owner parameter without a witness needs no specialization when the
    // member binds inside its owner, where swift sees the actual argument
    const witnessless = `generic${ownerParams.size ? ' owner' : ''}: no canonical witness for ${unresolved.join(', ')}`
    const bindsOpen =
      ['swift.method', 'swift.subscript', 'swift.property'].includes(kind) && openable
    if (unresolved.length && !bindsOpen) {
      skipped.push({ usr, path, reason: witnessless })
      continue
    }
    // objective-c erases generics, so reads go through the first witness while
    // typescript keeps the parameter generic
    const objcErasure =
      [...generics.objcOpen].length && ownerInfo?.objcWitnesses?.length
        ? bridge.index.get(ownerInfo.objcWitnesses[0])
        : undefined
    const swiftGenerics: Generics = objcErasure
      ? {
          ...generics,
          resolved: new Map([
            ...generics.resolved,
            ...[...generics.objcOpen].map((p): [string, SwiftType] => [
              p,
              {
                k: 'named',
                name: `${objcErasure.module}.${objcErasure.path.join('.')}`,
                usr: objcErasure.usr,
                args: [],
              },
            ]),
          ]),
        }
      : generics
    const specialization = generics.params.size
      ? Object.fromEntries(generics.resolved)
      : undefined
    // generic parameters bound where the entry runs stay open
    const replaceWith = (open: Set<string>) => (source: string) => {
      const names = [...swiftGenerics.resolved.keys()]
        .filter((name) => !open.has(name))
        .sort((a, b) => b.length - a.length)
      if (!names.length) return source
      const escaped = names.map((name) => name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'))
      return source.replace(
        new RegExp(`(?<![A-Za-z0-9_.])(?:${escaped.join('|')})(?![A-Za-z0-9_])`, 'g'),
        (name) =>
          typeText(bridge.substitute(swiftGenerics.resolved.get(name)!, swiftGenerics)),
      )
    }
    const replaceTypes = replaceWith(new Set())
    const specializedOwner = (info: DeclarationInfo) => {
      const used = new Set<string>()
      return `${info.module}.${info.path
        .map((name, i) => {
          const at = typePaths.get(
            `${info.module}.${info.path.slice(0, i + 1).join('.')}`,
          )
          const params = (at?.genericParameters ?? []).filter((p) => !used.has(p))
          params.forEach((p) => used.add(p))
          return (
            quote(name) +
            (params.length ? `<${params.map((p) => replaceTypes(p)).join(', ')}>` : '')
          )
        })
        .join('.')}`
    }
    const owner = ownerInfo ? specializedOwner(ownerInfo) : undefined
    const scoped = (expression: string) => {
      if (!ownerInfo) return expression
      // swift omits underscored members from the graph even when a public default names them.
      if (owner && /^_[A-Za-z]\w*$/.test(expression))
        return `${owner}.${member(expression)}`
      return expression.replace(/(?<![\w.])[A-Z]\w*/g, (name) => {
        for (let depth = ownerInfo.path.length; depth > 0; depth--) {
          const path = [...ownerInfo.path.slice(0, depth), name]
          if (typePaths.has(`${ownerInfo.module}.${path.join('.')}`))
            return `${ownerInfo.module}.${path.map(quote).join('.')}`
        }
        return name
      })
    }
    const receiver: SwiftType | undefined = ownerInfo
      ? {
          k: 'named',
          name: `${ownerInfo.module}.${ownerInfo.path.join('.')}`,
          usr: ownerInfo.usr,
          args: (ownerSymbol?.swiftGenerics?.parameters ?? []).map((p) =>
            bridge.substitute({ k: 'named', name: p.name, args: [] }, generics),
          ),
        }
      : undefined
    if (isStatic && ownerInfo?.kind === 'protocol') {
      skipped.push({ usr, path, reason: 'static protocol member' })
      continue
    }
    const valueOwner =
      ownerInfo &&
      ownerInfo.kind !== 'class' &&
      ownerInfo.kind !== 'actor' &&
      ownerInfo.kind !== 'protocol'
    const receiverType = ownerInfo?.kind === 'protocol' ? `any ${owner}` : owner
    const { base, labels } = splitTitle(symbol.pathComponents.at(-1)!)
    const push = (entry: Entry, open: boolean, mutates = false) => {
      if (unresolved.length && !open) {
        skipped.push({
          usr,
          path,
          reason: exclude.get(`open:${entry.key}`) ?? witnessless,
        })
        return
      }
      entries.push(entry)
      if (!open) return
      if (!opened.has(ownerUsr!))
        opened.set(ownerUsr!, {
          info: ownerInfo!,
          value: !!valueOwner,
          bodies: new Map(),
        })
      opened.get(ownerUsr!)!.bodies.set(entry, { body: entry.swift, mutates })
    }

    if (
      kind === 'swift.property' ||
      kind === 'swift.type.property' ||
      kind === 'swift.var'
    ) {
      const target =
        kind === 'swift.var'
          ? `${graph.module}.${member(base)}`
          : isStatic
            ? `${owner}.${member(base)}`
            : `o.${member(base)}`
      const receiverFor = (mutable: boolean, open: boolean) =>
        kind === 'swift.var' || isStatic
          ? ''
          : `${mutable ? 'var' : 'let'} o${open ? ' = self' : `: ${receiverType} = try c.receiver()`}; `
      const propertyFragments = symbol.declarationFragments ?? []
      const propertyName = propertyFragments.findIndex((f) => f.kind === 'identifier')
      const colon = propertyFragments.findIndex(
        (f, i) => i > propertyName && f.kind === 'text' && f.spelling.includes(':'),
      )
      const tail = propertyFragments.slice(colon)
      const body =
        colon < 0
          ? []
          : [
              {
                ...tail[0],
                spelling: tail[0].spelling.slice(tail[0].spelling.indexOf(':') + 1),
              },
              ...tail.slice(1),
            ]
      const brace = body.findIndex((f) => f.kind === 'text' && /[{=]/.test(f.spelling))
      const propertyType = body.length
        ? bridge.functions(
            bridge.substitute(
              parseType(
                brace < 0
                  ? body
                  : [
                      ...body.slice(0, brace),
                      { ...body[brace], spelling: body[brace].spelling.split(/[{=]/)[0] },
                    ],
              ),
              generics,
            ),
          )
        : undefined
      const propertyVersion = availableFrom(usr, propertyType ? [propertyType] : [])
      const accessor = /\{\s*get\s+([^}]*)\}/.exec(decl)?.[1] ?? ''
      const getAsync = /\basync\b/.test(accessor)
      const getThrows = /\bthrows\b/.test(accessor)
      let getValue = `${getThrows ? 'try ' : ''}${main || getAsync ? 'await ' : ''}${target}`
      // constrained extensions can give one static member several result types.
      if (
        isStatic &&
        specialization &&
        propertyType?.k === 'named' &&
        propertyType.args.length
      )
        getValue += ` as ${swiftType(propertyType, bridge.index)}`
      const encodedGet = propertyType ? outputValue(propertyType, getValue) : getValue
      const getOpen = opens(`${usr}:get`)
      if (!exclude.has(`${usr}:get`))
        push(
          {
            id: 0,
            key: `${usr}:get`,
            usr,
            owner,
            name: base,
            kind: 'get',
            isAsync: getAsync,
            main,
            params: [],
            returns: propertyType,
            specialization,
            receiver,
            swift: guarded(
              propertyVersion,
              `${receiverFor(false, getOpen)}return c.out(${encodedGet})`,
            ),
          },
          getOpen,
        )
      else skipped.push({ usr, path, reason: exclude.get(`${usr}:get`)! })
      const readOnly =
        /\blet\b/.test(decl) ||
        /\{\s*get\b(?![^}]*\bset\b)/.test(decl) ||
        /\bprivate\(set\)/.test(decl)
      if (!readOnly && exclude.has(`${usr}:set`))
        skipped.push({ usr, path, reason: exclude.get(`${usr}:set`)! })
      else if (!readOnly) {
        const setOpen = opens(`${usr}:set`)
        // a value receiver is written back: through the call, or to self
        // when the setter is bound inside its owner
        const writeBack =
          valueOwner && !isStatic && kind !== 'swift.var'
            ? setOpen
              ? '; self = o'
              : '; c.setReceiver(o)'
            : ''
        // a closure property stores a native closure that calls the javascript
        // function later, as an escaping callback argument does
        const fn = propertyType && functionOf(propertyType)
        if (
          fn &&
          (fn.fn.async ||
            fn.fn.throws ||
            !(
              (fn.fn.result.k === 'named' && fn.fn.result.name === 'Void') ||
              (fn.fn.result.k === 'tuple' && !fn.fn.result.items.length)
            ) ||
            fn.fn.params.some((p) => callbackOut(p.t)))
        ) {
          skipped.push({ usr, path, reason: 'closure property answers its caller' })
          continue
        }
        const names = fn ? fn.fn.params.map((_, n) => `p${n}`) : []
        const closure = fn
          ? `{ ${names.length ? `${names.join(', ')} in ` : ''}f(${names.map((n, at) => outputValue(fn.fn.params[at].t, n)).join(', ')}) }`
          : ''
        // typed first, so the compiler never infers the closure through the optional
        const fetch = !fn
          ? ''
          : fn.optional
            ? `let v: ${swiftType(propertyType!)}; if c.has(0) { let f = try c.callback(0); v = ${closure} } else { v = nil }; `
            : `let f = try c.callback(0); let v: ${swiftType(fn.fn)} = ${closure}; `
        const annotation =
          !fn && propertyType && usr.startsWith('c:objc(') && !overrides.has(usr)
            ? swiftPropertyType(propertyType, bridge.index)
            : undefined
        const value = fn
          ? 'v'
          : annotation
            ? `(try c.arg(0) as ${annotation})`
            : 'try c.arg(0)'
        push(
          {
            id: 0,
            key: `${usr}:set`,
            usr,
            owner,
            name: base,
            kind: 'set',
            isAsync: false,
            main,
            params: propertyType
              ? [
                  {
                    label: '_',
                    name: 'value',
                    type: propertyType,
                    optional: propertyType.k === 'optional',
                    hasDefault: false,
                  },
                ]
              : [],
            specialization,
            receiver,
            swift: guarded(
              propertyVersion,
              `${receiverFor(!!valueOwner, setOpen)}${fetch}${target} = ${value}${writeBack}; return c.void`,
            ),
          },
          setOpen,
          !!valueOwner,
        )
      }
      continue
    }

    const mutating = /\bmutating\b/.test(decl)
    const open = (kind === 'swift.method' || kind === 'swift.subscript') && opens(usr)
    const writeBack = open ? 'self = o' : 'c.setReceiver(o)'
    const parameters = symbol.functionSignature?.parameters ?? []
    // an objective-c initializer over an open parameter switches on the value's
    // witness; anything but a single direct value stays out for now
    if (
      kind === 'swift.init' &&
      [...generics.objcOpen].length &&
      ownerInfo?.objcWitnesses?.length
    ) {
      const genericAt = parameters.flatMap((p, i) => {
        try {
          const t = parameterType(p.declarationFragments)
          return t.k === 'named' && !t.args.length && generics.objcOpen.has(t.name)
            ? [i]
            : []
        } catch {
          return []
        }
      })
      if (genericAt.length === 1) {
        const witnesses = ownerInfo.objcWitnesses
          .map((u) => bridge.index.get(u))
          .filter((i): i is DeclarationInfo => !!i)
        if (witnesses.length === ownerInfo.objcWitnesses.length) {
          const at = genericAt[0]
          const defaults = parameterDefaults(symbol.declarationFragments ?? [])
          const entryParams: Entry['params'] = []
          const hoisted: string[] = []
          const fixed: string[] = []
          let simple = true
          parameters.forEach((parameter, i) => {
            const argLabel = labels[i] ?? '_'
            const prefix = argLabel === '_' ? '' : `${label(argLabel)}: `
            const name = parameter.internalName ?? parameter.name
            if (i === at) {
              entryParams.push({
                label: argLabel,
                name,
                type: parameterType(parameter.declarationFragments),
                optional: false,
                hasDefault: false,
              })
              hoisted.push(`let v${i}: Any = try c.arg(${entryParams.length - 1})`)
              return
            }
            // only plain values beside the switched one for now
            let type: SwiftType
            try {
              type = bridge.functions(
                bridge.substitute(
                  parameterType(parameter.declarationFragments),
                  generics,
                ),
              )
            } catch {
              simple = false
              return
            }
            if (
              usesObjcOpen(type, generics.objcOpen) ||
              type.k === 'function' ||
              type.k === 'variadic' ||
              type.k === 'inout' ||
              outPointee(type)
            ) {
              simple = false
              return
            }
            const defaultValue = defaults[i]
            if (
              defaultValue?.startsWith('#') ||
              !bridge.type(
                parameterType(parameter.declarationFragments),
                'input',
                generics,
              ).ok
            ) {
              simple = false
              return
            }
            const spelled = replaceTypes(
              swiftTypeText(
                parameterTypeFragments(parameter.declarationFragments),
              ).replace(/^inout\s+/, ''),
            )
            for (const ref of typeUsrs(type)) importType(ref)
            entryParams.push({
              label: argLabel,
              name,
              type,
              optional: type.k === 'optional',
              hasDefault: defaultValue !== undefined,
            })
            const value =
              defaultValue !== undefined
                ? `try c.arg(${entryParams.length - 1}, or: ${replaceTypes(scoped(defaultValue))})`
                : `try c.arg(${entryParams.length - 1})`
            hoisted.push(`let a${i} = (${value} as ${spelled})`)
            fixed.push(`${prefix}a${i}`)
          })
          if (simple) {
            for (const w of witnesses) imports.add(w.module)
            const qualified = (w: DeclarationInfo) =>
              `${w.module}.${w.path.map(quote).join('.')}`
            const ownerBase = `${ownerInfo.module}.${ownerInfo.path.map(quote).join('.')}`
            const valueLabel = labels[at] ?? '_'
            const valuePrefix = valueLabel === '_' ? '' : `${label(valueLabel)}: `
            // fixed arguments keep declaration order around the switched value
            const branchArgs = (w: string) =>
              parameters
                .map((_, i) => {
                  if (i === at) return `${valuePrefix}x`
                  const fixedAt =
                    fixed[parameters.slice(0, i).filter((_, j) => j !== at).length]
                  return fixedAt
                })
                .join(', ')
            const expected = witnesses.map((w) => w.path.join('.')).join(' | ')
            const cases = witnesses
              .map(
                (w) =>
                  `case let x as ${qualified(w)}: return c.out(${ownerBase}<${qualified(w)}>(${branchArgs(qualified(w))}))`,
              )
              .join('; ')
            const body = [
              ...hoisted,
              `switch v${at} { ${cases}; default: throw OneSDKError.badArgument(index: ${at}, expected: ${JSON.stringify(expected)}, got: String(describing: type(of: v${at}))) }`,
            ].join('; ')
            push(
              {
                id: 0,
                key: usr,
                usr,
                owner,
                name: base,
                kind: 'init',
                isAsync: false,
                main,
                params: entryParams,
                specialization,
                receiver,
                swift: guarded(
                  availableFrom(usr, [
                    ...entryParams.map((p) => p.type),
                    ...witnesses.map((w): SwiftType => ({
                      k: 'named',
                      name: `${w.module}.${w.path.join('.')}`,
                      usr: w.usr,
                      args: [],
                    })),
                  ]),
                  body,
                ),
              },
              false,
            )
            continue
          }
        }
        skipped.push({ usr, path, reason: 'objc generic init needs witnesses' })
        continue
      } else if (genericAt.length > 1) {
        skipped.push({ usr, path, reason: 'objc generic init needs a single value' })
        continue
      }
    }
    // an objective-c method taking an open parameter would narrow it to the
    // erasure witness; those need their own switch, still out
    if (
      (kind === 'swift.method' || kind === 'swift.subscript') &&
      [...generics.objcOpen].length &&
      parameters.some((p) => {
        try {
          return usesObjcOpen(parameterType(p.declarationFragments), generics.objcOpen)
        } catch {
          return false
        }
      })
    ) {
      skipped.push({ usr, path, reason: 'objc generic method needs a witness switch' })
      continue
    }
    // a caller-named generic runs a local generic function with P open; one
    // the compiler rejects falls back to the canonical witness, which needs
    // the type parameter to have a default
    const pickable = pickOf(bridge, symbol, ownerSymbol, generics)
    const pick = pickable && !exclude.has(`pick:${usr}`) ? pickable : undefined
    if (
      pickable &&
      !pick &&
      parameterDefaults(symbol.declarationFragments ?? [])[pickable.param] === undefined
    ) {
      skipped.push({ usr, path, reason: exclude.get(`pick:${usr}`)! })
      continue
    }
    const replace = open
      ? replaceWith(new Set([...ownerParams, 'Self']))
      : pick
        ? replaceWith(new Set([pick.name]))
        : replaceTypes
    let pickAt = -1
    const hoisted: string[] = []
    const args: string[] = []
    const outs: string[] = []
    const params: Entry['params'] = []
    let reason = ''
    let syncCallbacks = false
    const defaults = parameterDefaults(symbol.declarationFragments ?? [])
    parameters.forEach((parameter, i) => {
      const defaultValue = defaults[i]
      if (pick && i === pick.param) {
        pickAt = params.length
        const argLabel = labels[i] ?? '_'
        params.push({
          label: argLabel,
          name: parameter.internalName ?? parameter.name,
          type: parameterType(parameter.declarationFragments),
          optional: false,
          hasDefault: defaultValue !== undefined,
          typeNames: pick.choices.map((c) => c.name),
        })
        args.push(`${argLabel === '_' ? '' : `${label(argLabel)}: `}t`)
        return
      }
      // swift fills a parameter the bridge cannot carry, or one defaulting to a
      // caller macro such as #isolation, so javascript never passes it. judge
      // let an unbridgeable parameter through only when it has a default.
      if (
        defaultValue?.startsWith('#') ||
        !bridge.type(parameterType(parameter.declarationFragments), 'input', generics).ok
      ) {
        // a nil default stays explicit so newer overloads cannot make the call ambiguous.
        if (platform === 'macos' && defaultValue === 'nil') {
          const argLabel = labels[i] ?? '_'
          args.push(`${argLabel === '_' ? '' : `${label(argLabel)}: `}nil`)
        }
        return
      }
      const at = params.length
      const fragments = parameterTypeFragments(parameter.declarationFragments)
      const parsed = bridge.functions(
        bridge.substitute(parameterType(parameter.declarationFragments), generics),
      )
      const type = parsed.k === 'inout' ? parsed.t : parsed
      const argLabel = labels[i] ?? '_'
      const prefix = argLabel === '_' ? '' : `${label(argLabel)}: `
      const spelled = replace(swiftTypeText(fragments)).replace(/^inout\s+/, '')
      if (/\bsome\b/.test(spelled)) reason = 'opaque parameter'
      for (const ref of typeUsrs(type)) importType(ref)
      const name = parameter.internalName ?? parameter.name
      if (usr === 'c:@F@IOPSGetPowerSourceDescription' && i === 1) {
        // iops requires the original array element, not a bridged copy of its dictionary.
        params.push({
          label: argLabel,
          name,
          type: { k: 'named', name: 'UnsafeRawPointer', args: [] },
          optional: false,
          hasDefault: false,
        })
        args.push(
          `${prefix}Unmanaged<AnyObject>.fromOpaque(try c.arg(${at})).takeUnretainedValue()`,
        )
        return
      }
      const isInOut =
        parsed.k === 'inout' || new RegExp(`\\b${name}\\s*:\\s*inout\\b`).test(decl)
      if (isInOut) {
        hoisted.push(`var in${i}: ${spelled} = try c.arg(${at})`)
        outs.push(`${JSON.stringify(name)}: in${i}`)
        params.push({
          label: argLabel,
          name,
          type,
          optional: type.k === 'optional',
          hasDefault: defaultValue !== undefined,
          inout: true,
        })
        args.push(`${prefix}&in${i}`)
        return
      }
      const written = outPointee(type)
      if (written) {
        // spelled as the pointer, or through an alias such as NSErrorPointer
        const pointee =
          /^(?:Autoreleasing)?Unsafe\w*Pointer<(.*)>[?!]?$/s.exec(spelled)?.[1] ??
          typeText(written)
        hoisted.push(
          `var out${i}: ${pointee} = ${written.k === 'optional' ? 'nil' : 'false'}`,
        )
        // an unmanaged error transfers its retained value to arc on the way out
        outs.push(
          cErrorOut(written)
            ? `${JSON.stringify(name)}: out${i}?.takeRetainedValue()`
            : `${JSON.stringify(name)}: out${i}`,
        )
        params.push({
          label: argLabel,
          name,
          type,
          optional: true,
          hasDefault: true,
          out: true,
        })
        args.push(`${prefix}&out${i}`)
        return
      }
      params.push({
        label: argLabel,
        name,
        type,
        optional: type.k === 'optional',
        hasDefault: defaultValue !== undefined,
      })
      const fn = functionOf(type)
      if (fn) {
        // an async callback awaits the javascript promise; without throws a
        // rejected promise has no way back into swift
        if (fn.fn.async && !fn.fn.throws)
          reason = 'async callback: nonthrowing, so a rejected promise cannot reach swift'
        const names = fn.fn.params.map((_, n) => `p${n}`)
        const fetch = fn.optional
          ? `c.has(${at}) ? try c.callback(${at}) : nil`
          : `try c.callback(${at})`
        hoisted.push(`let f${i} = ${fetch}`)
        const outputs = fn.fn.params
          .map((p, n) => ({ n, type: callbackOut(p.t) }))
          .filter((p) => !!p.type)
        const callbackVoid =
          (fn.fn.result.k === 'named' && fn.fn.result.name === 'Void') ||
          (fn.fn.result.k === 'tuple' && !fn.fn.result.items.length)
        const canSync =
          !main &&
          !effectsOf(decl).isAsync &&
          !fn.fn.escaping &&
          !new RegExp(`\\b${name}\\s*:[^(),]*@escaping\\b`).test(decl)
        const needsSync = outputs.length > 0 || !callbackVoid || (fn.fn.throws && canSync)
        const values = names.map((n, at) => {
          const written = outputs.find((p) => p.n === at)
          const value = written
            ? `${n}.pointee${written.type!.k === 'named' && written.type!.name.split('.').at(-1) === 'ObjCBool' ? '.boolValue' : ''}`
            : outputValue(fn.fn.params[at].t, n)
          return written ? `["$out": ${value}]` : value
        })
        let body: string
        if (fn.fn.async) {
          if (outputs.length) reason = 'async callback: output parameters'
          const target = `f${i}${fn.optional ? '!' : ''}`
          body = callbackVoid
            ? `_ = try await ${target}.responseAsync([${values.join(', ')}])`
            : `return try await ${target}.resultAsync([${values.join(', ')}])`
        } else if (needsSync) {
          syncCallbacks = true
          if (!canSync)
            reason = 'synchronous callback requires a nonescaping JS-thread call'
          const target = `f${i}${fn.optional ? '!' : ''}`
          if (outputs.length) {
            if (
              !(
                (fn.fn.result.k === 'named' && fn.fn.result.name === 'Void') ||
                (fn.fn.result.k === 'tuple' && !fn.fn.result.items.length)
              )
            )
              reason = 'stop callback also returns a value'
            const writes = outputs
              .map(
                ({ n, type }) =>
                  `p${n}.pointee = ${type!.k === 'named' && type!.name.split('.').at(-1) === 'ObjCBool' ? `ObjCBool(try r.arg(${n + 1}) as Bool)` : `try r.arg(${n + 1})`}`,
              )
              .join('; ')
            const stops = outputs
              .map(
                ({ n, type }) =>
                  `p${n}.pointee = ${type!.k === 'named' && type!.name.split('.').at(-1) === 'ObjCBool' ? 'ObjCBool(true)' : 'true'}`,
              )
              .join('; ')
            body = `do { let r = try ${target}.response([${values.join(', ')}]); ${writes} } catch { c.failCallback(error); ${stops} }`
          } else if (
            (fn.fn.result.k === 'named' && fn.fn.result.name === 'Void') ||
            (fn.fn.result.k === 'tuple' && !fn.fn.result.items.length)
          )
            body = `_ = try ${target}.response([${values.join(', ')}])`
          else body = `return try ${target}.result([${values.join(', ')}])`
        } else body = `f${i}${fn.optional ? '?' : ''}(${values.join(', ')})`
        const closure = `{ ${names.length ? `${names.join(', ')} in ` : ''}${body} }`
        const bare = spelled.replace(/^\((.*)\)\?$/s, '$1')
        args.push(
          `${prefix}${fn.optional ? `(f${i} == nil ? nil : (${closure} as ${bare}))` : `(${closure} as ${spelled})`}`,
        )
        return
      }
      if (type.k === 'variadic') {
        reason = 'variadic'
        return
      }
      if (
        type.k === 'named' &&
        [
          'KeyPath',
          'WritableKeyPath',
          'ReferenceWritableKeyPath',
          'PartialKeyPath',
        ].includes(type.name.split('.').at(-1)!)
      ) {
        const paths = bridge.keyPaths(type, generics)
        if (paths.length) {
          const root = swiftType(type.args[0])
          const table = paths
            .map((p) => `${JSON.stringify(p.name)}: \\${root}.${member(p.name)}`)
            .join(', ')
          params[params.length - 1].keyPaths = paths.map((p) => p.name)
          args.push(
            `${prefix}(try c.keyPath(${at}, [${table}] as [String: ${spelled}]) as ${spelled})`,
          )
          return
        }
      }
      const value =
        defaultValue !== undefined
          ? `try c.arg(${at}, or: ${replace(scoped(defaultValue))})`
          : `try c.arg(${at})`
      args.push(`${prefix}(${value} as ${spelled})`)
    })
    if (!reason && exclude.has(usr)) reason = exclude.get(usr)!
    if (reason) {
      skipped.push({ usr, path, reason })
      continue
    }
    const { isAsync, throws } = effectsOf(decl)
    const returnsVoid =
      kind === 'swift.init' ? false : isVoid(symbol.functionSignature?.returns)
    let call: string
    let entryKind: Entry['kind']
    if (kind === 'swift.init') {
      if (!owner || ownerInfo?.kind === 'protocol') {
        skipped.push({ usr, path, reason: 'protocol initializer' })
        continue
      }
      // imported c memberwise initializers can collide with an overlay that
      // spells a field through CGFloat instead of Double. mutable c records
      // have the same memberwise semantics as trivial importer zeroing plus
      // writes. the whole-sdk index rules out custom overlay zero construction.
      const fields = (members.get(ownerUsr!) ?? []).flatMap((usr) => {
        const field = lookup(usr)
        return field?.kind.identifier === 'swift.property' &&
          usr.startsWith(`${ownerUsr}@FI@`)
          ? [field]
          : []
      })
      const fieldNames = new Set(fields.map((field) => field.pathComponents.at(-1)!))
      const cZeroInit = (members.get(ownerUsr!) ?? []).some((usr) => {
        const initializer = lookup(usr)
        return (
          usr === ownerInfo?.cZeroInit &&
          initializer?.kind.identifier === 'swift.init' &&
          !initializer.swiftExtension &&
          !initializer.synthesizedInit &&
          !initializer.functionSignature?.parameters?.length &&
          judge(bridge, initializer, ownerSymbol, platform).covered
        )
      })
      const cMemberwise =
        ownerUsr?.startsWith('c:@S@') &&
        usr.startsWith('s:So') &&
        !symbol.swiftExtension &&
        cZeroInit &&
        parameters.length > 0 &&
        fields.length === parameters.length &&
        fields.every((field) => /^var\s/.test(text(field.declarationFragments ?? []))) &&
        params.length === parameters.length &&
        !hoisted.length &&
        !outs.length &&
        !isAsync &&
        !throws &&
        !syncCallbacks &&
        params.every((p) => p.label === p.name && fieldNames.has(p.name) && !p.hasDefault)
      if (cMemberwise) {
        // a function reference fixes the arity: overlay initializers whose
        // parameters all have defaults cannot replace the importer zero init.
        hoisted.push(`var aggregate = (${owner}.init as () -> ${owner})()`)
        params.forEach((p, i) =>
          hoisted.push(
            `aggregate.${member(p.name)} = ${args[i].slice(`${label(p.label)}: `.length)}`,
          ),
        )
        call = 'aggregate'
      } else call = `${owner}(${args.join(', ')})`
      entryKind = 'init'
    } else if (kind === 'swift.subscript') {
      // coredata's public string subscript has a local implementation but no
      // runtime export. its native getter bridges the key and calls valueForKey:;
      // use that public accessor with the same swift bridging and entry identity.
      call =
        usr === 's:So15NSManagedObjectC8CoreDataEyypSgSScip'
          ? `o.value(forKey: ${args[0]})`
          : `${isStatic ? owner : 'o'}[${args.join(', ')}]`
      entryKind = 'subscript'
    } else if (kind === 'swift.func') {
      call = `${graph.module}.${member(base)}(${args.join(', ')})`
      entryKind = 'function'
    } else {
      call = `${isStatic ? owner : 'o'}.${member(base)}(${args.join(', ')})`
      entryKind = isStatic ? 'static' : 'method'
    }
    const returnType =
      !returnsVoid && kind !== 'swift.init'
        ? bridge.functions(
            bridge.substitute(
              parseType(symbol.functionSignature?.returns ?? []),
              generics,
            ),
          )
        : undefined
    // swift 6.4 crashes deserializing these CoreNFC async overlay bodies with
    // c++ interop. the overlays convert raw response flags to option sets; resume
    // from the public Result overload, which performs the sdk's conversion,
    // while keeping the async entry's signature, identity and output handling.
    if (
      graph.module === 'CoreNFC' &&
      owner === 'CoreNFC.NFCISO15693Tag' &&
      isAsync &&
      ['authenticate', 'keyUpdate', 'readBuffer', 'sendRequest'].includes(base)
    ) {
      const result = replace(swiftTypeText(symbol.functionSignature!.returns!))
      // argument decoding can throw; the continuation body cannot.
      const inputs = args.map((arg, i) => {
        const argLabel = labels[i] ?? '_'
        const prefix = argLabel === '_' ? '' : `${label(argLabel)}: `
        hoisted.push(`let a${i} = ${arg.slice(prefix.length)}`)
        return `${prefix}a${i}`
      })
      call = `withCheckedThrowingContinuation { (continuation: CheckedContinuation<${result}, any Error>) in o.${member(base)}(${[...inputs, 'resultHandler: { continuation.resume(with: $0) }'].join(', ')}) }`
    }
    if (specialization && returnType)
      call = `(${call} as ${replace(swiftTypeText(symbol.functionSignature?.returns ?? []))})`
    const needsReceiver =
      (entryKind === 'method' || entryKind === 'subscript') && !isStatic
    const lines = [
      ...(needsReceiver
        ? [
            `${mutating ? 'var' : 'let'} o${open ? ' = self' : `: ${receiverType} = try c.receiver()`}`,
          ]
        : []),
      ...hoisted,
    ]
    const effects = `${throws ? 'try ' : ''}${isAsync || main ? 'await ' : ''}`
    // an Unmanaged result transfers ownership before crossing: +1 for Create and
    // Copy, +0 for Get; anything else stays a handle
    const unmanaged = returnType ? unmanagedReturn(returnType, base) : undefined
    const taken = unmanaged
      ? `r${returnType!.k === 'optional' ? '?' : ''}.take${unmanaged.retained ? 'Retained' : 'Unretained'}Value()`
      : 'r'
    const returned = returnType
      ? outputValue(unmanaged?.inner ?? returnType, unmanaged ? taken : 'r')
      : 'r'
    if (outs.length) {
      lines.push(returnsVoid ? `${effects}${call}` : `let r = ${effects}${call}`)
      if (syncCallbacks) lines.push('try c.checkCallbacks()')
      if (mutating) lines.push(writeBack)
      lines.push(`return c.outs(${returnsVoid ? 'nil' : returned}, [${outs.join(', ')}])`)
    } else if (returnsVoid) {
      lines.push(`${effects}${call}`)
      if (syncCallbacks) lines.push('try c.checkCallbacks()')
      if (mutating) lines.push(writeBack)
      lines.push('return c.void')
    } else if (
      unmanaged ||
      mutating ||
      syncCallbacks ||
      (returnType && needsOutputConversion(returnType))
    ) {
      lines.push(`let r = ${effects}${call}`)
      if (syncCallbacks) lines.push('try c.checkCallbacks()')
      if (mutating) lines.push(writeBack)
      lines.push(`return c.out(${returned})`)
    } else {
      lines.push(`return c.out(${effects}${call})`)
    }
    let body = lines.join('; ')
    let entrySpecialization = specialization
    let entryReturns = returnType
    if (pick && pickAt >= 0) {
      // javascript names the type; its value types read as unknown
      const any: SwiftType = { k: 'named', name: 'Any', args: [] }
      const chosen: Generics = {
        ...generics,
        resolved: new Map([...generics.resolved, [pick.name, any]]),
      }
      entrySpecialization = Object.fromEntries(chosen.resolved)
      entryReturns =
        returnType &&
        bridge.functions(
          bridge.substitute(parseType(symbol.functionSignature?.returns ?? []), chosen),
        )
      const waits = isAsync || main
      const fallback = pick.choices.find((c) => c.name === 'String') ?? pick.choices[0]
      const name =
        defaults[pick.param] !== undefined
          ? `try c.arg(${pickAt}, or: ${JSON.stringify(fallback.name)}) as String`
          : `try c.arg(${pickAt}) as String`
      body =
        `func oneSDKPick<${pick.name}: ${pick.requirements.join(' & ')}>(_ t: ${pick.name}.Type) ${waits ? 'async ' : ''}throws -> Any { ${body} }; ` +
        `let type: String = ${name}; switch type { ${pick.choices.map((c) => `case ${JSON.stringify(c.name)}: return try ${waits ? 'await ' : ''}oneSDKPick(${c.swift}.self)`).join('; ')}; ` +
        `default: throw OneSDKError.badArgument(index: ${pickAt}, expected: ${JSON.stringify(pick.choices.map((c) => c.name).join(' | '))}, got: type) }`
    }
    push(
      {
        id: 0,
        key: usr,
        usr,
        owner,
        name: base,
        kind: entryKind,
        isAsync,
        main,
        params,
        specialization: entrySpecialization,
        receiver,
        syncCallbacks: syncCallbacks || undefined,
        returns: entryReturns,
        swift: guarded(
          availableFrom(usr, [
            ...params.map((p) => p.type),
            ...(returnType ? [returnType] : []),
            ...Object.values(open || pick ? {} : (specialization ?? {})),
          ]),
          body,
        ),
      },
      open,
      mutating,
    )
  }

  entries.sort((a, b) => (a.key < b.key ? -1 : a.key > b.key ? 1 : 0))
  assignEntryIds(entries)
  return emit

  function emit({
    conformancesOnly = false,
    omitConformances = false,
    table = graph.module,
    nativeName = graph.module,
    entryIds,
    protocolUsrs,
    warm,
  }: Omit<EmitOptions, 'unlinked'> = {}): ModuleOutput {
    // rendering writes to entries, so each render has its own
    const copies = new Map<Entry, Entry>()
    for (const entry of entries)
      if (entryIds === undefined || entryIds.has(entry.id))
        copies.set(entry, { ...entry })
    const selectedEntries = [...copies.values()]
    const omitted = [...skipped]
    // swift needs a second import to pass a type the framework's own import does
    // not bring, and that framework is one the app launches without. its entries
    // compile only into an app that asks for it.
    const cold = warm
      ? [...imports].filter(
          (m) => m !== graph.module && m !== 'Foundation' && !warm.has(m),
        )
      : []
    if (cold.length)
      for (const entry of selectedEntries) {
        const modules = new Set(
          entryUsrs(entry).map((usr) => bridge.index.get(usr)?.module),
        )
        const requires = cold.filter((m) => modules.has(m))
        if (requires.length) entry.requires = requires
      }
    // the table opens the receiver as the owner's protocol, whose extension
    // holds the member bodies with the owner's generic parameters in scope
    const openings = [...opened].flatMap(([ownerUsr, { info, value, bodies }]) => {
      const selectedBodies = [...bodies].flatMap(
        ([entry, body]): [Entry, typeof body][] => {
          const copy = copies.get(entry)
          return copy ? [[copy, body]] : []
        },
      )
      if (!selectedBodies.length) return []
      const protocol = `OneSDKOpen_${nativeName}_${info.path.join('_').replace(/\W/g, '_')}`
      // a member writing a value receiver goes through a mutating requirement,
      // and the table writes the opened value back to the handle
      const method = ({ isAsync }: Entry, mutates: boolean) =>
        `${mutates ? 'Mutate' : ''}${isAsync ? 'Async' : mutates ? '' : 'Sync'}`
      // framework tables share one native module and can extend the same owner.
      // scope witnesses as well as protocols so each table keeps its own bodies.
      const witness = (name: string) => `oneSDK${name}_${nativeName}`
      const signature = (name: string, conforming: boolean) =>
        `${name.startsWith('Mutate') && (value || !conforming) ? 'mutating ' : ''}func ${witness(name)}(_ id: Int64, _ c: OneSDKCall) ${name.endsWith('Async') ? 'async ' : ''}throws -> Any`
      const names = ['Sync', 'Async', 'Mutate', 'MutateAsync']
      const methods = names.map((name) => {
        const cases = selectedBodies
          .filter(([entry, { mutates }]) => method(entry, mutates) === name)
          .sort(([a], [b]) => a.id - b.id)
          .map(([entry, { body }]) =>
            gate(entry, `    case ${entry.id}: ${body}`, platform),
          )
        return `  ${signature(name, true)} {
    switch id {
${cases.map((line) => `${line}\n`).join('')}    default: throw OneSDKError.unknownSymbol("${graph.module}.\\(id)")
    }
  }`
      })
      for (const [entry, { mutates }] of selectedBodies) {
        const call = `try ${entry.isAsync ? 'await ' : ''}o.${witness(method(entry, mutates))}(${entry.id}, c)`
        entry.swift = mutates
          ? `var o: any ${protocol} = try c.receiver(); let r = ${call}; c.setReceiver(o); return r`
          : `let o: any ${protocol} = try c.receiver(); return ${call}`
      }
      const version = availableFrom(ownerUsr, [])
      return `// open ${ownerUsr}
protocol ${protocol} {
${names.map((name) => `  ${signature(name, false)}`).join('\n')}
}
${needsCheck(version, platform) ? `@available(${domain} ${version}, *)\n` : ''}extension ${info.module}.${info.path.map(quote).join('.')}: ${protocol} {
${methods.join('\n')}
}`
    })
    // public getters can await main; key-path observation already runs on that actor.
    // decided here, while swift bodies exist; app manifests keep only the kind
    for (const e of selectedEntries) {
      if (
        e.kind !== 'get' ||
        e.isAsync ||
        e.receiver?.k !== 'named' ||
        !e.swift.includes(observedGetter(e))
      )
        continue
      if (e.usr.startsWith('c:objc(')) e.observation = 'kvo'
      else if (bridge.index.get(e.receiver.usr ?? '')?.conformsTo?.includes(OBSERVABLE))
        e.observation = 'tracking'
    }
    const classNames = new Map<string, string>()
    if (!conformancesOnly) {
      const classUSR = 'c:objc(cs)'
      for (const entry of selectedEntries) {
        for (const usr of [entry.owner, ...entryUsrs(entry)]) {
          if (!usr?.startsWith(classUSR)) continue
          const info = bridge.index.get(usr)
          if (info)
            classNames.set(
              `${info.module}.${info.path.join('.')}`,
              usr.slice(classUSR.length),
            )
        }
      }
    }
    const registerClassNames = classNames.size
      ? `#if arch(wasm32) || arch(wasm64)
  func registerClassNames() {
    OneSDKTables.registerClassNames([
${[...classNames].map(([swift, objc]) => `      ${JSON.stringify(swift)}: ${JSON.stringify(objc)},`).join('\n')}
    ])
  }
#endif
`
      : ''
    const swift = renderSwift(
      graph.module,
      nativeName,
      platform,
      table,
      [...imports].sort(),
      cold,
      conformancesOnly ? [] : selectedEntries,
      [
        ...(omitConformances ? [] : conformances),
        ...(conformancesOnly ? [] : openings),
      ].sort(),
      registerClassNames,
      bridge.index,
      overrides,
      () => emitProtocols(graph, bridge, all, exclude, omitted, protocolUsrs),
    )
    const body = swift.replace(/^import \S+\n/gm, '').replace(registerClassNames, '')
    const mentions = (text: string, module: string) =>
      new RegExp(`\\b${module}\\.`).test(text) ||
      [...(importedNames.get(module) ?? [])].some((name) =>
        new RegExp(`\\b${name}\\b`).test(text),
      )
    if (warm && cold.length) {
      // a framework named outside the gated entries is one every app compiles
      const always = body.replace(/^#if ONE_SDK_.*\n[\s\S]*?^#endif\n/gm, '')
      const needed = cold.filter((m) => mentions(always, m))
      if (needed.length)
        return emit({
          conformancesOnly,
          omitConformances,
          table,
          nativeName,
          entryIds,
          protocolUsrs,
          warm: new Set([...warm, ...needed]),
        })
    }
    return {
      module: graph.module,
      entries: selectedEntries,
      skipped: omitted,
      gated: cold,
      swift: swift.replace(/^import (\S+)\n/gm, (line, module) =>
        module === 'Foundation' ||
        module === 'One' ||
        moduleImports.includes(module) ||
        mentions(body, module)
          ? line
          : '',
      ),
    }
  }
}

function emitConformance(
  symbol: Symbol,
  bridge: Bridge,
  memberUsrs: string[],
  byUsr: Map<string, Symbol>,
  requirements: Set<string>,
  platform: AppleSdkPlatform,
  typeVersion: string | undefined,
  unlinked: ReadonlySet<string> | undefined,
) {
  const info = bridge.index.get(symbol.identifier.precise)
  if (!info || symbol.swiftGenerics?.parameters?.length) return null
  const type = `${info.module}.${info.path.map(quote).join('.')}`
  const visible = memberUsrs
    .toSorted()
    .filter((usr) => !unlinked?.has(usr))
    .map((usr) => byUsr.get(usr))
    .filter((m): m is Symbol => !!m && inUniverse(m, requirements, platform))
  const versionOf = new Map(
    visible.map((m) => [m.pathComponents.at(-1)!, introducedOn(m, platform)]),
  )
  // members newer than the type join the list only where they exist
  const { domain } = appleSdkTargets[platform]
  const list = (names: string[]) => {
    const always = names.filter(
      (n) =>
        !needsCheck(laterVersion(versionOf.get(n), typeVersion), platform) ||
        laterVersion(typeVersion, versionOf.get(n)) === typeVersion,
    )
    const later = names.filter((n) => !always.includes(n))
    // Self.member, not a leading dot: a same-named global (a cf constant beside
    // an extensible-enum member) makes the implicit member ambiguous.
    const literal = (ns: string[]) =>
      `[${ns.map((n) => `(${JSON.stringify(n)}, Self.${member(n)})`).join(', ')}]`
    if (!later.length) return literal(always)
    return `{ var out: [(String, Self)] = ${literal(always)}; ${later.map((n) => `if #available(${domain} ${versionOf.get(n)}, *) { out.append((${JSON.stringify(n)}, Self.${member(n)})) }`).join('; ')}; return out }()`
  }
  const available = needsCheck(typeVersion, platform)
    ? `@available(${domain} ${typeVersion}, *)\n`
    : ''
  if (info.kind === 'enum' && info.cases?.length && !info.payload) {
    const cases = visible
      .filter((m) => m.kind.identifier === 'swift.enum.case')
      .map((m) => m.pathComponents.at(-1)!)
    if (!cases.length) return null
    return `${available}extension ${type}: @retroactive OneSDKNamedCases {\n  public static var oneSDKCases: [(String, Self)] { ${list(cases)} }\n}`
  }
  const constants = visible
    .filter(
      (m) =>
        m.kind.identifier === 'swift.type.property' &&
        m.declarationFragments?.some(
          (f) => f.kind === 'typeIdentifier' && f.preciseIdentifier === info.usr,
        ),
    )
    .map((m) => m.pathComponents.at(-1)!)
  if (info.optionSet) {
    return `${available}extension ${type}: @retroactive OneSDKNamedOptions {\n  public static var oneSDKOptions: [(String, Self)] { ${list(constants)} }\n}`
  }
  if (info.rawValue && info.kind === 'struct') {
    return `${available}extension ${type}: @retroactive OneSDKNamedConstants {\n  public static var oneSDKConstants: [(String, Self)] { ${list(constants)} }\n}`
  }
  return null
}

// a browser app loads its code in parts, and a call loads the part its group is in
const CHUNK = 16

/** finds the group of an ascending entry list that holds an id, halving the list at each step. */
function groupSearch(entries: Entry[], call: (group: number) => string): string {
  const search = (from: number, to: number, indent: string): string => {
    if (to - from === 1) {
      const slice = entries.slice(from * CHUNK, to * CHUNK)
      return `${indent}if id >= (${slice[0].id} as Int64) && id <= (${slice.at(-1)!.id} as Int64) { return ${call(from)} }`
    }
    const middle = (from + to) >> 1
    return `${indent}if id < (${entries[middle * CHUNK].id} as Int64) {
${search(from, middle, `${indent}  `)}
${indent}} else {
${search(middle, to, `${indent}  `)}
${indent}}`
  }
  return entries.length ? search(0, Math.ceil(entries.length / CHUNK), '    ') : ''
}

// the runtime keys what a call retains by argument name: a setter by its
// property and other entries by parameter, so init(delegate:) and the
// delegate setter fill one slot. out parameters take no argument.
const argumentNames = (e: Entry) =>
  e.kind === 'set' ? [e.name] : e.params.filter((p) => !p.out).map((p) => p.name)

const gate = (e: Entry, line: string, platform: AppleSdkPlatform) =>
  e.requires
    ? `#if ${e.requires.map(frameworkFlag).join(' && ')}
${line}
#else
    case ${e.id}: throw OneSDKError.unsupported(${JSON.stringify(`${e.usr} in an app that does not import ${e.requires.map((m) => `one/${platform}/${m}`).join(' and ')}`)})
#endif`
    : line

function renderSwift(
  module: string,
  nativeName: string,
  platform: AppleSdkPlatform,
  table: string,
  imports: string[],
  cold: string[],
  entries: Entry[],
  conformances: string[],
  registerClassNames: string,
  index: Bridge['index'],
  overrides: ReadonlySet<string>,
  protocols: () => string,
) {
  // range dispatch requires numeric order even when the SDK prunes symbols.
  entries = [...entries].sort((a, b) => a.id - b.id)
  const name = `OneSDK_${nativeName}`
  const sync = entries.filter((e) => !e.isAsync && !e.main)
  const async = entries.filter((e) => e.isAsync || e.main)
  // stable ids interleave sync and async entries, so async range guards catch
  // sync ids too; these reject before any dispatch, and the async fallthrough
  // runs the rest through the existing sync cases off the calling thread
  const syncCallbackIds = sync.filter((e) => e.syncCallbacks).map((e) => e.id)
  // actor-isolated defaults such as #isolation are evaluated in the caller context.
  const chunks = (list: Entry[], isAsync: boolean) => {
    const out: string[] = []
    for (let at = 0; at < list.length; at += CHUNK) {
      const slice = list.slice(at, at + CHUNK)
      out.push(`  static func ${isAsync ? 'async' : 'sync'}${at / CHUNK}(_ id: Int64, _ c: OneSDKCall) ${isAsync ? 'async ' : ''}throws -> Any {
    switch id {
${slice.map((e) => gate(e, `    case ${e.id}: ${e.main ? `return try await { @MainActor in ${e.swift} }()` : e.swift}`, platform)).join('\n')}
    default: ${isAsync ? 'return try await OneSDKBackground.run { try sync(id, c) }' : `throw OneSDKError.unknownSymbol("${module}.\\(id)")`}
    }
  }`)
    }
    return out
  }
  const observed = entries.flatMap((e) => {
    if (!e.observation || !e.receiver) return []
    const type = swiftType(e.receiver)
    const path = String.fromCharCode(92) + type + '.' + member(e.name)
    const annotation =
      e.observation === 'kvo' && e.returns && !overrides.has(e.usr)
        ? swiftPropertyType(e.returns, index)
        : undefined
    const keyPath = annotation ? `${path} as KeyPath<${type}, ${annotation}>` : path
    const swift = e.swift.replace(
      observedGetter(e),
      `let o: ${type} = try c.receiver(); return try OneSDKObservations.${e.observation}(o, ${keyPath}, emit)`,
    )
    return swift === e.swift ? [] : [{ ...e, swift }]
  })
  const observations: string[] = []
  for (let at = 0; at < observed.length; at += CHUNK) {
    const slice = observed.slice(at, at + CHUNK)
    observations.push(`  @MainActor static func observe${at / CHUNK}(_ id: Int64, _ c: OneSDKCall, _ emit: @escaping (Any) -> Void) throws -> OneSDKSubscription {
    switch id {
${slice.map((e) => gate(e, `    case ${e.id}: ${e.swift}`, platform)).join('\n')}
    default: throw OneSDKError.unsupported("observable property ${module}.\\(id)")
    }
  }`)
  }
  const named = entries.filter((e) => argumentNames(e).length)
  const names: string[] = []
  for (let at = 0; at < named.length; at += CHUNK) {
    const slice = named.slice(at, at + CHUNK)
    names.push(`  static func names${at / CHUNK}(_ id: Int64) -> [String]? {
    switch id {
${slice.map((e) => `    case ${e.id}: return ${JSON.stringify(argumentNames(e))}`).join('\n')}
    default: return nil
    }
  }`)
  }
  return `// generated by packages/one/codegen/sdk/emit.ts; do not edit
import Foundation
import One
${imports
  .filter((m) => m !== 'Foundation')
  .map((m) =>
    cold.includes(m) ? `#if ${frameworkFlag(m)}\nimport ${m}\n#endif` : `import ${m}`,
  )
  .join('\n')}

${conformances.join('\n\n')}

@objc(OneSDKTable_${table}) final class OneSDKTable_${nativeName}: NSObject, OneSDKTable {
${registerClassNames}  @MainActor func observe(_ id: Int64, _ call: OneSDKCall, _ emit: @escaping (Any) -> Void) throws -> OneSDKSubscription { try ${name}.observe(id, call, emit) }
  func argumentNames(_ id: Int64) -> [String] { ${name}.argumentNames(id) }
  func sync(_ id: Int64, _ call: OneSDKCall) throws -> Any { try ${name}.sync(id, call) }
  func async(_ id: Int64, _ call: OneSDKCall) async throws -> Any { try await ${name}.async(id, call) }
}

enum ${name} {
  @MainActor static func observe(_ id: Int64, _ c: OneSDKCall, _ emit: @escaping (Any) -> Void) throws -> OneSDKSubscription {
${groupSearch(observed, (group) => `try observe${group}(id, c, emit)`)}
    throw OneSDKError.unsupported("observable property ${module}.\\(id)")
  }

  static func argumentNames(_ id: Int64) -> [String] {
${groupSearch(named, (group) => `names${group}(id) ?? []`)}
    return []
  }

${syncCallbackIds.length ? `  static let syncCallbackIds: Set<Int64> = [${syncCallbackIds.join(', ')}]\n\n` : ''}  static func sync(_ id: Int64, _ c: OneSDKCall) throws -> Any {
${groupSearch(sync, (group) => `try sync${group}(id, c)`)}
    throw OneSDKError.unknownSymbol("${module}.\\(id)")
  }

  static func async(_ id: Int64, _ c: OneSDKCall) async throws -> Any {
${syncCallbackIds.length ? `    if syncCallbackIds.contains(id) { throw OneSDKError.unsupported("async ${module}.\\(id) with synchronous callbacks") }\n` : ''}${groupSearch(async, (group) => `try await async${group}(id, c)`)}
    return try await OneSDKBackground.run { try sync(id, c) }
  }

${[...names, ...observations, ...chunks(sync, false), ...chunks(async, true)].join('\n\n')}
}

${protocols()}
`
}
