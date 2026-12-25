import { relative } from '@one/host-paths/path'
import { transpileAcornFn } from 'tinyest-for-wgsl'
import { parseShader } from './shaderSyntax'
import { SourceEdits } from './sourceEdits'
import { applySourceEdits } from './sourceSyntax'
import type { CompilerPlugin } from './types'

type Node = { type: string; start: number; end: number } & Record<string, unknown>

const isNode = (value: unknown): value is Node =>
  value !== null &&
  typeof value === 'object' &&
  'type' in value &&
  typeof value.type === 'string' &&
  'start' in value &&
  typeof value.start === 'number' &&
  'end' in value &&
  typeof value.end === 'number'

function child(node: Node, name: string) {
  const value = node[name]
  return isNode(value) ? value : undefined
}

function list(value: unknown): Node[] {
  return Array.isArray(value) ? value.filter(isNode) : []
}

function label(node: Node | undefined): string | undefined {
  if (node?.type === 'MemberExpression') return label(child(node, 'property'))
  if (node?.type === 'Identifier' || node?.type === 'PrivateIdentifier')
    return typeof node.name === 'string' ? node.name : undefined
}

function propertyName(node: Node | undefined) {
  return node?.type === 'Literal' && typeof node.value === 'string'
    ? node.value
    : label(node)
}

function binding(node: Node | undefined): [string, Node] | undefined {
  if (!node) return
  const [key, value] =
    node.type === 'VariableDeclarator'
      ? ['id', 'init']
      : node.type === 'AssignmentExpression'
        ? ['left', 'right']
        : node.type === 'Property' || node.type === 'PropertyDefinition'
          ? ['key', 'value']
          : []
  if (!key || !value) return
  const name = label(child(node, key))
  const expression = child(node, value)
  return name && expression ? [name, expression] : undefined
}

const functionTypes = new Set([
  'ArrowFunctionExpression',
  'FunctionExpression',
  'FunctionDeclaration',
])
const shells = new Set(['fn', 'vertexFn', 'fragmentFn', 'computeFn'])
const resources = new Set([
  ...shells,
  'bindGroupLayout',
  'vertexLayout',
  'privateVar',
  'workgroupVar',
  'immediateVar',
  'const',
  'slot',
  'accessor',
  'mutableAccessor',
  'comptime',
  'createBuffer',
  'createMutable',
  'createReadonly',
  'createUniform',
  'createQuerySet',
  'createPipeline',
  'createComputePipeline',
  'createGuardedComputePipeline',
  'createRenderPipeline',
  'createTexture',
  'createSampler',
  'createComparisonSampler',
  'struct',
  'unstruct',
  'createView',
])
const operators = new Map([
  ['+', '__tsover_add'],
  ['-', '__tsover_sub'],
  ['*', '__tsover_mul'],
  ['/', '__tsover_div'],
  ['%', '__tsover_mod'],
])

function aliasPath(node: Node | undefined): string | undefined {
  if (node?.type === 'Identifier') return label(node)
  if (node?.type === 'MemberExpression') {
    const property = propertyName(child(node, 'property'))
    const object = aliasPath(child(node, 'object'))
    if (object && property)
      return property === '~unstable' ? object : object + '.' + property
  }
}

function requiresName(
  node: Node,
  shellArgument: (node: Node) => Node | undefined,
): boolean {
  if (node.type === 'TaggedTemplateExpression') {
    const tag = child(node, 'tag')
    return tag ? requiresName(tag, shellArgument) : false
  }
  if (node.type !== 'CallExpression') return false
  if (shellArgument(node)) return true
  const callee = child(node, 'callee')
  if (!callee) return false
  if (callee.type === 'Identifier') return resources.has(label(callee) ?? '')
  if (callee.type !== 'MemberExpression') return false
  const property = label(child(callee, 'property'))
  if (property === '$name') return false
  if (property && resources.has(property)) return true
  const object = child(callee, 'object')
  return object ? requiresName(object, shellArgument) : false
}

function mentionsMetadata(node: Node): boolean {
  if (
    node.type === 'MemberExpression' &&
    propertyName(child(node, 'property')) === '__TYPEGPU_META__'
  )
    return true
  return Object.values(node).some((value) =>
    isNode(value) ? mentionsMetadata(value) : list(value).some(mentionsMetadata),
  )
}

function hasMetadata(node: Node, parent: Node | undefined, call: Node | undefined) {
  if (
    parent?.type !== 'AssignmentExpression' ||
    parent.right !== node ||
    call?.type !== 'CallExpression' ||
    list(call.arguments)[0] !== parent
  )
    return false
  const callee = child(call, 'callee')
  const receiver = callee && child(callee, 'object')
  return (
    callee?.type === 'MemberExpression' &&
    propertyName(child(callee, 'property')) === 'set' &&
    receiver !== undefined &&
    mentionsMetadata(receiver)
  )
}

function shaderTree(input: unknown): unknown {
  if (Array.isArray(input)) return input.map(shaderTree)
  if (!isNode(input)) return input
  if (
    [
      'TSAsExpression',
      'TSSatisfiesExpression',
      'TSNonNullExpression',
      'TSTypeAssertion',
    ].includes(input.type)
  )
    return shaderTree(input.expression)
  if (input.type === 'Literal' && typeof input.bigint === 'string')
    return { ...input, value: BigInt(input.bigint) }
  const entry: Record<string, unknown> = {}
  for (const [name, value] of Object.entries(input)) {
    if (name === 'parent') continue
    entry[name] =
      input.type === 'BlockStatement' && name === 'body'
        ? list(value)
            .filter((statement) => typeof statement.directive !== 'string')
            .map(shaderTree)
        : shaderTree(value)
  }
  return entry
}

function encodedMetadata(node: Node, name: string | undefined) {
  const prepared = shaderTree(node)
  const { params, body, externalNames }: ReturnType<typeof transpileAcornFn> =
    Reflect.apply(transpileAcornFn, undefined, [prepared])
  const externals = [...externalNames]
    .map(([key, value]) => JSON.stringify(key) + ': () => ' + value)
    .join(',')
  return `{ v: 2, name: ${JSON.stringify(name) ?? 'undefined'}, ast: ${JSON.stringify({ params, body })}, externals: { ${externals} } }`
}

function transformTypegpu(source: string, program: unknown) {
  if (!isNode(program) || program.type !== 'Program')
    throw Error('Expected Bun’s ESTree program')
  const edits = new SourceEdits(source)
  const hoisted: [start: number, end: number, before: number][] = []
  const imports = new Set<string>()
  for (const statement of list(program.body)) {
    if (
      statement.type !== 'ImportDeclaration' ||
      child(statement, 'source')?.value !== 'typegpu'
    )
      continue
    for (const specifier of list(statement.specifiers)) {
      const local = label(child(specifier, 'local'))
      if (!local) continue
      if (
        specifier.type === 'ImportDefaultSpecifier' ||
        label(child(specifier, 'imported')) === 'tgpu'
      )
        imports.add(local)
      if (specifier.type === 'ImportNamespaceSpecifier') imports.add(local + '.tgpu')
    }
  }

  function shellArgument(node: Node) {
    if (node.type !== 'CallExpression') return
    const callee = child(node, 'callee')
    const base = callee && child(callee, 'callee')
    if (callee?.type !== 'CallExpression' || base?.type !== 'MemberExpression') return
    const alias = aliasPath(child(base, 'object'))
    const method = label(child(base, 'property'))
    const arguments_ = list(node.arguments)
    if (
      alias &&
      imports.has(alias) &&
      method &&
      shells.has(method) &&
      arguments_.length === 1
    ) {
      const argument = arguments_[0]
      if (functionTypes.has(argument.type)) return argument
    }
  }

  function replaceOperator(node: Node) {
    if (node.type !== 'BinaryExpression' && node.type !== 'AssignmentExpression') return
    if (typeof node.operator !== 'string') return
    const assignment = node.type === 'AssignmentExpression'
    const symbol =
      assignment && node.operator.endsWith('=')
        ? node.operator.slice(0, -1)
        : node.operator
    const helper = operators.get(symbol)
    const left = child(node, 'left')
    const right = child(node, 'right')
    if (!helper || !left || !right) return
    const prefix =
      (assignment ? edits.slice(left.start, left.end) + ' = ' : '') + helper + '('
    if (node.start < left.start) edits.overwrite(node.start, left.start, prefix)
    else edits.prependRight(left.start, prefix)
    edits.overwrite(left.end, right.start, ', ')
    if (right.end < node.end) edits.overwrite(right.end, node.end, ')')
    else edits.appendLeft(right.end, ')')
  }

  function walk(
    node: Node,
    parent: Node | undefined,
    scope: Node,
    inShader: boolean,
    annotate = false,
    grandParent?: Node,
  ) {
    const method =
      parent?.value === node &&
      (parent.type === 'MethodDefinition' ||
        (parent.type === 'Property' &&
          (parent.method === true || parent.kind !== 'init')))
    const fn = !method && functionTypes.has(node.type)
    const body = fn ? child(node, 'body') : undefined
    const directive =
      body &&
      !hasMetadata(node, parent, grandParent) &&
      list(body.body).some((statement) => statement.directive === 'use gpu')
    if (directive && inShader) throw Error("Nesting 'use gpu' functions is not allowed")
    const shell = shellArgument(node)
    const nextScope = node.type === 'BlockStatement' ? node : scope
    for (const [key, value] of Object.entries(node)) {
      if (key === 'parent') continue
      for (const group of Array.isArray(value) ? value : [value])
        if (isNode(group))
          walk(
            group,
            node,
            nextScope,
            Boolean(inShader || directive),
            group === shell,
            parent,
          )
    }
    if (inShader) replaceOperator(node)
    if (fn && (directive || annotate)) {
      const name = binding(parent)?.[0] ?? label(child(node, 'id'))
      const metadata = encodedMetadata(node, name)
      const prefix =
        '(/*#__PURE__*/($ => (globalThis.__TYPEGPU_META__ ??= new WeakMap()).set($.f = ('
      const suffix = '), ' + metadata + ') && $.f)({}))'
      if (node.type === 'FunctionDeclaration' && name) {
        const exportKind =
          parent?.type === 'ExportDefaultDeclaration'
            ? 'default'
            : parent?.type === 'ExportNamedDeclaration'
              ? 'named'
              : undefined
        const outer = exportKind && parent ? parent : node
        const first = list(scope.body).find(
          (statement) => typeof statement.directive !== 'string',
        )
        const at = first?.start ?? outer.start
        if (exportKind)
          edits.overwrite(
            outer.start,
            node.start,
            exportKind === 'default'
              ? `export default ${name}; `
              : `export { ${name} }; `,
          )
        edits.prependRight(node.start, `const ${name} = ${prefix}`)
        edits.appendLeft(node.end, suffix + ';\n')
        if (at < node.start) hoisted.push([node.start, node.end, at])
      } else {
        edits.appendLeft(node.start, prefix)
        edits.prependRight(node.end, suffix)
      }
    }
    const named = binding(node)
    if (named && requiresName(named[1], shellArgument)) {
      const [name, expression] = named
      edits.appendLeft(
        expression.start,
        '(/*#__PURE__*/(globalThis.__TYPEGPU_AUTONAME__ ?? (a => a))(',
      )
      edits.prependRight(expression.end, ', ' + JSON.stringify(name) + '))')
    }
  }

  walk(program, undefined, program, false)
  for (const [start, end, before] of hoisted.reverse()) edits.move(start, end, before)
  return edits
}

const typegpuCandidate = /["']use gpu["']|["']typegpu(?:\/[^"']*)?["']/

export function typegpu(root: string): CompilerPlugin {
  return {
    name: 'one:typegpu',
    transform: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(module, path) {
        if (
          typeof module.contents !== 'string' ||
          !typegpuCandidate.test(module.contents)
        )
          return
        let program: unknown
        try {
          program = parseShader(module.contents, path)
        } catch (cause) {
          throw new Error(`Could not parse ${relative(root, path)} for TypeGPU`, {
            cause,
          })
        }
        const edits = transformTypegpu(module.contents, program)
        if (edits.hasChanged()) return applySourceEdits(module, path, edits)
      },
    },
  }
}
