import { oxcErrorText, parseSync, Visitor, type Program, type Span } from './oxc'
import { SourceEdits } from './sourceEdits'
import type { LoadedModule } from './types'

export const scannedModuleInputs = new WeakMap<
  LoadedModule,
  {
    contents: string
    loader: LoadedModule['loader']
    input: ReturnType<typeof scanModuleInput>
  }
>()

export function scanSource(program: Program, web: boolean) {
  const imports: { path: string; kind: string; typeOnly?: boolean }[] = []
  const importRanges: Span[] = []
  const requireRanges: Span[] = []
  const unboundCalls = new Set<number>()
  const topLevelAwaits: TopLevelAwait[] = []
  let topLevelForAwait = false
  const imported = new Set<string>()
  if (web) {
    for (const statement of program.body) {
      if (statement.type !== 'ImportDeclaration') continue
      for (const binding of statement.specifiers) imported.add(binding.local.name)
    }
  }
  let asyncDepth = 0
  const enter = ({ async }: { async: boolean }) => {
    if (async) asyncDepth++
  }
  const exit = ({ async }: { async: boolean }) => {
    if (async) asyncDepth--
  }
  new Visitor({
    FunctionDeclaration: enter,
    'FunctionDeclaration:exit': exit,
    FunctionExpression: enter,
    'FunctionExpression:exit': exit,
    ArrowFunctionExpression: enter,
    'ArrowFunctionExpression:exit': exit,
    AwaitExpression(node) {
      if (!asyncDepth)
        topLevelAwaits.push({
          start: node.start,
          argument: node.argument.start,
          end: node.end,
        })
    },
    ForOfStatement(node) {
      if (node.await && !asyncDepth) topLevelForAwait = true
    },
    ImportDeclaration(node) {
      importRanges.push({ start: node.start, end: node.end })
      imports.push({
        path: node.source.value,
        kind: 'import-statement',
        typeOnly:
          node.importKind === 'type' ||
          (node.specifiers.length > 0 &&
            node.specifiers.every(
              (specifier) =>
                specifier.type === 'ImportSpecifier' && specifier.importKind === 'type',
            )),
      })
    },
    ExportNamedDeclaration(node) {
      if (!node.source) return
      importRanges.push({ start: node.start, end: node.end })
      imports.push({
        path: node.source.value,
        kind: 'import-statement',
        typeOnly:
          node.exportKind === 'type' ||
          (node.specifiers.length > 0 &&
            node.specifiers.every((specifier) => specifier.exportKind === 'type')),
      })
    },
    ExportAllDeclaration(node) {
      importRanges.push({ start: node.start, end: node.end })
      imports.push({
        path: node.source.value,
        kind: 'import-statement',
        typeOnly: node.exportKind === 'type',
      })
    },
    CallExpression(node) {
      if (node.callee.type !== 'Identifier') return
      const { name, start } = node.callee
      if (imported.has(name)) unboundCalls.add(start)
      if (name !== 'require') return
      requireRanges.push({ start: node.start, end: node.end })
      const [argument] = node.arguments
      if (argument?.type === 'Literal' && typeof argument.value === 'string')
        imports.push({ path: argument.value, kind: 'require-call' })
    },
    ImportExpression(node) {
      if (node.source.type === 'Literal' && typeof node.source.value === 'string')
        imports.push({ path: node.source.value, kind: 'dynamic-import' })
    },
  }).visit(program)
  return {
    imports,
    importRanges,
    requireRanges,
    unboundCalls,
    topLevelAwait: topLevelForAwait || topLevelAwaits.length > 0,
    topLevelAwaits,
    topLevelForAwait,
  }
}

type TopLevelAwait = Span & { argument: number }
export const TOP_LEVEL_AWAIT_CALL = '__oneTopLevelAwait'

// bun 1.5 refuses top-level await in cjs output, which the engine runs in an
// async factory: bun compiles each await as a call that restoreTopLevelAwaits
// turns back into the await
export function hideTopLevelAwaits(
  id: string,
  source: string,
  { topLevelAwaits, topLevelForAwait }: ReturnType<typeof scanSource>,
): SourceEdits | undefined {
  if (topLevelForAwait)
    throw new Error(`${id}: a top-level for await cannot compile to a native module`)
  if (!topLevelAwaits.length) return
  const edits = new SourceEdits(source)
  for (const { start, argument, end } of topLevelAwaits) {
    edits.overwrite(start, argument, `${TOP_LEVEL_AWAIT_CALL}(`)
    edits.appendLeft(end, ')')
  }
  return edits
}

export function restoreTopLevelAwaits(path: string, code: string, edits: SourceEdits) {
  const parsed = parseSync(path, code)
  if (parsed.errors.length) throw new Error(oxcErrorText(code, parsed.errors))
  new Visitor({
    CallExpression({ callee, start, end }) {
      if (callee.type !== 'Identifier' || callee.name !== TOP_LEVEL_AWAIT_CALL) return
      edits.overwrite(start, callee.end, '(await')
      edits.appendLeft(end, ')')
    },
  }).visit(parsed.program)
}

export function scanModuleInput(path: string, code: string, web: boolean) {
  const parsed = parseSync(path, code)
  if (parsed.errors.length) return { error: oxcErrorText(code, parsed.errors) }
  return { source: scanSource(parsed.program, web) }
}

type Require = { kind: 'require'; start: number; argument?: Span & { value: string } }
type Interop = {
  kind: 'interop'
  start: number
  callee: Span & { name: string }
  specifier?: string
  mode?: Span
}
type Imported = { kind: 'imported'; callee: Span }

export function scanModuleOutput(path: string, code: string, dev: boolean) {
  const parsed = parseSync(path, code)
  if (parsed.errors.length) throw new Error(oxcErrorText(code, parsed.errors))

  const emitted = new Set<string>()
  const required = new Set<string>()
  const imports: { start: number; literal: boolean }[] = []
  const refreshDuplicates: Span[] = []
  const calls: (Require | Interop | Imported)[] = []
  const catchBlocks: { end: number; depth: number }[] = []
  let functionDepth = 0
  const enterFunction = () => {
    functionDepth++
  }
  const exitFunction = () => {
    functionDepth--
  }
  const { program } = parsed
  new Visitor({
    TryStatement(node) {
      if (node.handler) catchBlocks.push({ end: node.block.end, depth: functionDepth })
    },
    'TryStatement:exit'(node) {
      if (node.handler) catchBlocks.pop()
    },
    FunctionDeclaration: enterFunction,
    'FunctionDeclaration:exit': exitFunction,
    FunctionExpression: enterFunction,
    'FunctionExpression:exit': exitFunction,
    ArrowFunctionExpression: enterFunction,
    'ArrowFunctionExpression:exit': exitFunction,
    CallExpression(node) {
      const { callee, start } = node
      if (callee.type !== 'Identifier') {
        if (
          callee.type === 'MemberExpression' &&
          callee.object.type === 'Identifier' &&
          callee.object.name.startsWith('import_')
        )
          calls.push({
            kind: 'imported',
            callee: { start: callee.start, end: callee.end },
          })
        return
      }
      const [first, mode] = node.arguments
      if (
        first?.type === 'CallExpression' &&
        first.callee.type === 'Identifier' &&
        first.callee.name === 'require' &&
        (!mode || (mode.type === 'Literal' && mode.value === 1))
      ) {
        const [specifier] = first.arguments
        calls.push({
          kind: 'interop',
          start,
          callee: { name: callee.name, start: callee.start, end: callee.end },
          specifier:
            specifier?.type === 'Literal' && typeof specifier.value === 'string'
              ? specifier.value
              : undefined,
          mode: mode && { start: mode.start, end: mode.end },
        })
      }
      if (callee.name !== 'require') return
      let argument: Require['argument']
      if (first?.type === 'Literal' && typeof first.value === 'string') {
        emitted.add(first.value)
        if (!catchBlocks.some(({ end, depth }) => start < end && depth === functionDepth))
          required.add(first.value)
        if (node.arguments.length === 1)
          argument = { value: first.value, start: first.start, end: first.end }
      }
      calls.push({ kind: 'require', start, argument })
    },
    ImportExpression(node) {
      const { source } = node
      if (source.type === 'Literal' && typeof source.value === 'string') {
        emitted.add(source.value)
        imports.push({ start: node.start, literal: true })
      } else imports.push({ start: node.start, literal: false })
    },
  }).visit(program)

  if (dev) {
    const lexical = new Set<string>()
    const statements = program.body
    for (let i = 0; i < statements.length; i++) {
      const statement = statements[i]
      if (statement.type !== 'VariableDeclaration') continue
      if (statement.kind !== 'var') {
        for (const declaration of statement.declarations) {
          if (declaration.id.type === 'Identifier') lexical.add(declaration.id.name)
        }
        continue
      }
      const [declaration] = statement.declarations
      const next = statements[i + 1]
      if (
        statement.declarations.length === 1 &&
        declaration.id.type === 'Identifier' &&
        declaration.init?.type === 'Identifier' &&
        declaration.id.name === declaration.init.name &&
        lexical.has(declaration.id.name) &&
        next?.type === 'ExpressionStatement' &&
        next.expression.type === 'CallExpression' &&
        next.expression.callee.type === 'Identifier' &&
        next.expression.callee.name === '$RefreshReg$'
      )
        refreshDuplicates.push({ start: statement.start, end: statement.end })
    }
  }
  return { emitted, required, imports, refreshDuplicates, calls }
}
