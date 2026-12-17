import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import {
  parseSync,
  Visitor,
  type Function as TSDeclareFunction,
  type TSInterfaceDeclaration,
  type TSTypeAliasDeclaration,
  type VariableDeclaration,
} from '../../../packages/one-bundler/src/oxc'

// the web-platform globals a browser and One's native runtime (Bun on JavaScriptCore)
// both provide, extracted from TypeScript's own lib.dom.d.ts so the types cannot drift
// from the platform's. the Bun this script runs on is the oracle for native: a root it
// lacks fails the build, and members that mention a class it lacks are dropped.
const roots = [
  'AbortController',
  'AbortSignal',
  'Blob',
  'ByteLengthQueuingStrategy',
  'CompressionStream',
  'CountQueuingStrategy',
  'CustomEvent',
  'DOMException',
  'DecompressionStream',
  'ErrorEvent',
  'File',
  'FormData',
  'Headers',
  'MessageChannel',
  'MessageEvent',
  'MessagePort',
  'PerformanceObserver',
  'ReadableStream',
  'Request',
  'Response',
  'TextDecoder',
  'TextDecoderStream',
  'TextEncoder',
  'TextEncoderStream',
  'TransformStream',
  'URL',
  'URLPattern',
  'URLSearchParams',
  'WebSocket',
  'WritableStream',
  'atob',
  'btoa',
  'crypto',
  'fetch',
  'navigator',
  'performance',
  'queueMicrotask',
  'reportError',
  'structuredClone',
]

// the browser surface of these is far larger than what native has; each is flattened
// to the members Bun's instance has
const restricted: Record<string, readonly string[]> = {
  Navigator: ['hardwareConcurrency', 'platform', 'userAgent'],
  Performance: [
    'clearMarks',
    'clearMeasures',
    'getEntries',
    'getEntriesByName',
    'getEntriesByType',
    'mark',
    'measure',
    'now',
    'timeOrigin',
  ],
}

type Span = { start: number; end: number }
type Piece = { text: string; references: Set<string>; key?: string }
type Reference = { name: string; start: number }
type Declaration = {
  node:
    | TSInterfaceDeclaration
    | TSTypeAliasDeclaration
    | TSDeclareFunction
    | VariableDeclaration
  source: string
  references: Reference[]
}

// the type names each span mentions, found once per file
function referencesIn(declaration: Declaration, span: Span) {
  return new Set(
    declaration.references
      .filter(({ start }) => start >= span.start && start < span.end)
      .map(({ name }) => name),
  )
}

function parse(path: string, declared: Map<string, Declaration[]>) {
  const source = readFileSync(path, 'utf8')
  const result = parseSync(path, source, { lang: 'dts' })
  if (result.errors.length)
    throw new Error(result.errors.map(({ message }) => message).join('\n'))
  const references: Reference[] = []
  new Visitor({
    TSTypeReference({ typeName, start }) {
      const root = typeName.type === 'TSQualifiedName' ? typeName.left : typeName
      if (root.type === 'Identifier') references.push({ name: root.name, start })
    },
    TSInterfaceHeritage({ expression, start }) {
      if (expression.type === 'Identifier')
        references.push({ name: expression.name, start })
    },
    TSTypeQuery({ exprName, start }) {
      if (exprName.type === 'Identifier') references.push({ name: exprName.name, start })
    },
  }).visit(result.program)
  const add = (name: string, node: Declaration['node']) =>
    declared.set(name, [...(declared.get(name) ?? []), { node, source, references }])
  for (const node of result.program.body) {
    if (
      node.type === 'TSInterfaceDeclaration' ||
      node.type === 'TSTypeAliasDeclaration' ||
      node.type === 'TSDeclareFunction'
    ) {
      if (node.id) add(node.id.name, node)
    } else if (node.type === 'VariableDeclaration') {
      for (const { id } of node.declarations)
        if (id.type === 'Identifier') add(id.name, node)
    }
  }
}

export function webGlobals(owned: ReadonlySet<string>, typescript: string) {
  const declared = new Map<string, Declaration[]>()
  for (const file of [
    'lib.dom.d.ts',
    'lib.dom.iterable.d.ts',
    'lib.dom.asynciterable.d.ts',
  ])
    parse(join(typescript, 'lib', file), declared)

  // a class or function the dom lib declares that Bun lacks
  const absent = (name: string) =>
    !owned.has(name) &&
    !restricted[name] &&
    !!declared
      .get(name)
      ?.some(
        ({ node }) =>
          node.type !== 'TSInterfaceDeclaration' &&
          node.type !== 'TSTypeAliasDeclaration',
      ) &&
    !(name in globalThis)
  for (const name of roots)
    if (absent(name) || !declared.has(name))
      throw new Error(`${name} is not declared by lib.dom.d.ts and provided by Bun`)

  const slice = ({ source }: Declaration, span: Span) =>
    source.slice(span.start, span.end)
  const mentionsAbsent = (names: Set<string>) => [...names].some(absent)

  // members of an interface, with those native cannot honor dropped
  const memberPieces = (
    declaration: Declaration,
    node: TSInterfaceDeclaration,
  ): Piece[] =>
    node.body.body.flatMap((member) => {
      const found = referencesIn(declaration, member)
      if (mentionsAbsent(found)) return []
      const key =
        (member.type === 'TSPropertySignature' || member.type === 'TSMethodSignature') &&
        member.key.type === 'Identifier'
          ? member.key.name
          : undefined
      return [{ text: slice(declaration, member), references: found, key }]
    })

  function declarationPiece(declaration: Declaration): Piece {
    const { node } = declaration
    const whole = {
      text: slice(declaration, node),
      references: referencesIn(declaration, node),
    }
    if (node.type === 'TSTypeAliasDeclaration') {
      // a union keeps the members native has
      const alias = node.typeAnnotation
      if (alias.type !== 'TSUnionType') return whole
      const kept = alias.types.filter(
        (type) => !mentionsAbsent(referencesIn(declaration, type)),
      )
      return {
        text: `${declaration.source.slice(node.start, alias.start)}${kept
          .map((type) => slice(declaration, type))
          .join(' | ')};`,
        references: new Set(kept.flatMap((type) => [...referencesIn(declaration, type)])),
      }
    }
    if (node.type !== 'TSInterfaceDeclaration') return whole
    const members = memberPieces(declaration, node)
    const header = { start: node.start, end: node.body.start }
    return {
      text: `${slice(declaration, header)}{\n${members
        .map((member) => '  ' + member.text)
        .join('\n')}\n}`,
      references: new Set([
        ...referencesIn(declaration, header),
        ...members.flatMap((member) => [...member.references]),
      ]),
    }
  }

  // an interface with only the members native has, folded in from its mixins
  function flatten(name: string): Piece {
    const only = restricted[name] ?? []
    const members: Piece[] = []
    const seen = new Set<string>()
    const walk = (current: string) => {
      if (seen.has(current)) return
      seen.add(current)
      for (const declaration of declared.get(current) ?? []) {
        const { node } = declaration
        if (node.type !== 'TSInterfaceDeclaration') continue
        for (const member of memberPieces(declaration, node))
          if (member.key && only.includes(member.key)) members.push(member)
        for (const { expression } of node.extends)
          if (expression.type === 'Identifier') walk(expression.name)
      }
    }
    walk(name)
    const keys = new Set(members.map((member) => member.key))
    const missing = only.filter((key) => !keys.has(key))
    if (missing.length)
      throw new Error(`${name} lacks ${missing.join(', ')} in lib.dom.d.ts`)
    return {
      text: `interface ${name} {\n${members.map((member) => '  ' + member.text).join('\n')}\n}`,
      references: new Set(members.flatMap((member) => [...member.references])),
    }
  }

  const included = new Set<string>()
  const pieces = new Map<string, Piece[]>()
  const queue = [...roots]
  for (const name of queue) {
    if (included.has(name) || owned.has(name) || absent(name)) continue
    const found = declared.get(name)
    if (!found) continue
    included.add(name)
    const parts = restricted[name] ? [flatten(name)] : found.map(declarationPiece)
    pieces.set(name, parts)
    for (const part of parts) queue.push(...part.references)
  }
  const text = [...included]
    .sort()
    .flatMap((name) => (pieces.get(name) ?? []).map((part) => part.text))
    .join('\n')
  return { names: roots, text }
}
