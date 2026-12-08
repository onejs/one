import { createRequire } from 'node:module'
import { SourceEdits } from './sourceEdits'

type Range = [start: number, end: number]
type FlowNode = { type: string; range: Range } & Record<string, any>
type FlowProgram = FlowNode & {
  body: FlowNode[]
  tokens: { value: string; range: Range }[]
}
type FlowTransform = (
  program: FlowProgram,
  options: Record<string, unknown>,
) => FlowProgram

type FlowParser = {
  FlowVisitorKeys: Record<string, readonly string[]>
  parse(source: string, options: { flow: 'detect' | 'all'; tokens: true }): FlowProgram
  Transforms: {
    transformComponentSyntax: FlowTransform
    transformMatchSyntax: FlowTransform
    transformEnumSyntax: FlowTransform
  }
}

export function resolveFlowSyntax(require: NodeJS.Require) {
  const reactNative = createRequire(require.resolve('react-native/package.json'))
  const entry = reactNative.resolve('flow-parser')
  const parser: FlowParser = reactNative(entry)
  return { parser, entry, reactNative }
}

const droppedStatements = new Set(['TypeAlias', 'OpaqueType', 'InterfaceDeclaration'])
const typeFields = [
  'typeAnnotation',
  'typeParameters',
  'typeArguments',
  'superTypeArguments',
  'superTypeParameters',
  'returnType',
  'predicate',
  'variance',
]

export function stripFlowSource(
  flow: FlowParser,
  source: string,
  generateViewConfig?: () => string,
) {
  const keys = flow.FlowVisitorKeys
  const parse = () => flow.parse(source, { flow: 'detect', tokens: true })
  const program = parse()
  const edits = new SourceEdits(source)
  const components = new Map<number, FlowNode>()
  const matches = new Map<number, { parent: FlowNode; key: string; index: number }>()
  const preparedNodes = new Map<string, FlowNode>()
  const componentExports = new Map<number, FlowNode>()
  const componentStarts = new Set<number>()
  const forwardRefs = new Map<
    number,
    { name: string; implementation: string; before: number }
  >()
  function codegenCall(node: FlowNode) {
    while (
      node &&
      ['AsExpression', 'TypeCastExpression', 'AsConstExpression'].includes(node.type)
    )
      node = node.expression
    return node?.type === 'CallExpression' && node.callee.type === 'Identifier'
      ? node.callee.name
      : undefined
  }
  const viewConfig =
    generateViewConfig &&
    program.body.find(
      (node: FlowNode) =>
        node.type === 'ExportDefaultDeclaration' &&
        codegenCall(node.declaration) === 'codegenNativeComponent',
    )

  const children = (node: FlowNode, visit: (value: FlowNode) => void) => {
    for (const key of keys[node.type] ?? []) {
      const value = node[key]
      if (Array.isArray(value)) {
        for (const one of value) if (one?.type) visit(one)
      } else if (value?.type) visit(value)
    }
  }
  function wrapper(node: FlowNode) {
    const item = node.type === 'VariableDeclaration' ? node.declarations[0] : undefined
    if (!item || !componentStarts.has(node.range[0])) return
    const call = item.init
    if (
      call?.callee?.object?.name === 'React' &&
      call.callee.property?.name === 'forwardRef'
    )
      return { name: item.id.name, implementation: call.arguments[0].name }
  }
  function collectPrepared(node: FlowNode) {
    if (node.__componentDeclaration) components.set(node.range[0], node)
    if (node.range?.[1] > node.range?.[0])
      preparedNodes.set(node.type + ':' + node.range.join(':'), node)
    if (Array.isArray(node.body)) {
      for (const [index, statement] of node.body.entries()) {
        const parsed = wrapper(statement)
        if (!parsed) continue
        const next = node.body
          .slice(index + 1)
          .find(
            (value: FlowNode) => !wrapper(value) && value.range?.[1] > value.range?.[0],
          )
        if (!next) throw Error('Missing statement following Flow ref wrapper')
        const before = (componentExports.get(next.range[0]) ?? next).range[0]
        forwardRefs.set(statement.range[0], { ...parsed, before })
      }
    }
    children(node, collectPrepared)
  }
  let hasComponents = false
  function collectOriginal(node: FlowNode, parent?: FlowNode, key = '', index = -1) {
    if (node.type === 'ComponentDeclaration') {
      hasComponents = true
      componentStarts.add(node.range[0])
      if (
        parent?.type === 'ExportDefaultDeclaration' ||
        parent?.type === 'ExportNamedDeclaration'
      )
        componentExports.set(node.range[0], parent)
    }
    if (node.type === 'MatchStatement' || node.type === 'MatchExpression') {
      matches.set(node.range[0], { parent: parent ?? program, key, index })
    }
    for (const key of keys[node.type] ?? []) {
      const value = node[key]
      if (Array.isArray(value)) {
        value.forEach((child, index) => {
          if (child?.type) collectOriginal(child, node, key, index)
        })
      } else if (value?.type) collectOriginal(value, node, key)
    }
  }
  collectOriginal(program)
  if (hasComponents || matches.size) {
    let prepared = parse()
    if (hasComponents) prepared = flow.Transforms.transformComponentSyntax(prepared, {})
    if (matches.size) prepared = flow.Transforms.transformMatchSyntax(prepared, {})
    collectPrepared(prepared)
  }

  const tokens = program.tokens
  function after(position: number) {
    let low = 0
    let high = tokens.length
    while (low < high) {
      const mid = (low + high) >>> 1
      if (tokens[mid].range[0] < position) low = mid + 1
      else high = mid
    }
    return low
  }
  const remove = (node: { range: Range } | null | undefined) => {
    if (node?.range) edits.remove(...node.range)
  }

  function editSpecifiers(node: FlowNode, field: string) {
    const items = node.specifiers ?? []
    if (
      items.length &&
      items.every((item: FlowNode) => item[field] === 'type' || item[field] === 'typeof')
    ) {
      remove(node)
      return true
    }
    for (let index = 0; index < items.length; index++) {
      const item = items[index]
      if (item[field] !== 'type' && item[field] !== 'typeof') continue
      remove(item)
      const following = tokens[after(item.range[1])]
      if (following?.value === ',') remove(following)
    }
    return false
  }

  function render(node: FlowNode): string {
    if (node.range?.[1] > node.range?.[0]) {
      visit(node)
      return edits.slice(...node.range)
    }
    switch (node.type) {
      case 'Identifier':
        return node.name
      case 'Literal':
        return node.raw ?? JSON.stringify(node.value)
      case 'BlockStatement':
        return '{' + node.body.map(render).join('\n') + '}'
      case 'BreakStatement':
        return 'break' + (node.label ? ' ' + render(node.label) : '') + ';'
      case 'LabeledStatement':
        return render(node.label) + ': ' + render(node.body)
      case 'IfStatement':
        return (
          'if (' +
          render(node.test) +
          ') ' +
          render(node.consequent) +
          (node.alternate ? ' else ' + render(node.alternate) : '')
        )
      case 'BinaryExpression':
      case 'LogicalExpression':
        return (
          '(' + render(node.left) + ' ' + node.operator + ' ' + render(node.right) + ')'
        )
      case 'UnaryExpression':
        return '(' + node.operator + ' ' + render(node.argument) + ')'
      case 'ConditionalExpression':
        return (
          '(' +
          render(node.test) +
          ' ? ' +
          render(node.consequent) +
          ' : ' +
          render(node.alternate) +
          ')'
        )
      case 'MemberExpression':
        return (
          render(node.object) +
          (node.computed
            ? '[' + render(node.property) + ']'
            : '.' + render(node.property))
        )
      case 'CallExpression':
        return render(node.callee) + '(' + node.arguments.map(render).join(', ') + ')'
      case 'NewExpression':
        return (
          'new ' + render(node.callee) + '(' + node.arguments.map(render).join(', ') + ')'
        )
      case 'ArrayExpression':
        return '[' + node.elements.map(render).join(', ') + ']'
      case 'ObjectExpression':
        return '{' + node.properties.map(render).join(', ') + '}'
      case 'Property':
        return render(node.key) + ': ' + render(node.value)
      case 'ArrowFunctionExpression':
        return (
          '((' + node.params.map(pattern).join(', ') + ') => ' + render(node.body) + ')'
        )
      case 'ReturnStatement':
        return 'return ' + render(node.argument) + ';'
      case 'ThrowStatement':
        return 'throw ' + render(node.argument) + ';'
      case 'VariableDeclaration':
        return node.kind + ' ' + node.declarations.map(render).join(', ') + ';'
      case 'VariableDeclarator':
        return render(node.id) + ' = ' + render(node.init)
      case 'ExportDefaultDeclaration':
        return 'export default ' + render(node.declaration) + ';'
      default:
        throw Error('Unrecognized generated Flow node ' + node.type)
    }
  }

  function pattern(node: FlowNode): string {
    switch (node.type) {
      case 'Identifier':
        return node.name
      case 'ObjectPattern':
        return '{' + node.properties.map(pattern).join(', ') + '}'
      case 'ArrayPattern':
        return (
          '[' +
          node.elements.map((entry: any) => (entry ? pattern(entry) : '')).join(', ') +
          ']'
        )
      case 'Property':
        if (node.shorthand && node.value.type === 'Identifier') return node.value.name
        if (node.shorthand && node.value.type === 'AssignmentPattern')
          return pattern(node.value)
        return pattern(node.key) + ': ' + pattern(node.value)
      case 'AssignmentPattern': {
        const right: FlowNode = node.right
        visit(right)
        return pattern(node.left) + ' = ' + edits.slice(...right.range)
      }
      case 'RestElement':
        return '...' + pattern(node.argument)
      case 'Literal':
        return node.raw ?? JSON.stringify(node.value)
      default:
        throw Error('Unrecognized Flow component pattern ' + node.type)
    }
  }

  function visit(node: FlowNode) {
    if (generateViewConfig && node === viewConfig) {
      edits.overwrite(node.range[0], node.range[1], generateViewConfig())
      return
    }
    if (viewConfig && node.type === 'ExportNamedDeclaration') {
      const variable = node.declaration?.declarations?.[0]
      if (variable && codegenCall(variable.init) === 'codegenNativeCommands') {
        if (variable.id.name !== 'Commands')
          throw Error('Native commands must be exported with the name Commands')
        remove(node)
        return
      }
      if (
        variable?.id.name === 'Commands' ||
        node.specifiers?.some((spec: any) => spec.local?.name === 'Commands')
      )
        throw Error('Commands is reserved for codegenNativeCommands')
    }
    if (
      droppedStatements.has(node.type) ||
      node.type.startsWith('Declare') ||
      (node.type.startsWith('Import') &&
        ['type', 'typeof'].includes(node.importKind) &&
        node.type.endsWith('Declaration')) ||
      (node.type.startsWith('Export') && node.exportKind === 'type')
    ) {
      remove(node)
      return
    }
    if (
      node.type === 'PropertyDefinition' &&
      node.key.type !== 'PrivateIdentifier' &&
      !node.value &&
      !node.decorators?.length
    ) {
      remove(node)
      return
    }
    if (node.type === 'ComponentDeclaration') {
      const fn = components.get(node.range[0])
      if (!fn) throw Error('Flow component missing its lowered function')
      const ref = forwardRefs.get(node.range[0])
      if (ref) {
        const exported = componentExports.get(node.range[0])
        if (exported) {
          edits.remove(exported.range[0], node.range[0])
          const expression =
            exported.type === 'ExportDefaultDeclaration'
              ? 'default ' + ref.name
              : '{' + ref.name + '}'
          edits.appendLeft(node.range[1], '\nexport ' + expression + ';')
        }
      }
      edits.overwrite(
        node.range[0],
        node.body.range[0],
        (fn.async ? 'async ' : '') +
          'function ' +
          fn.id.name +
          '(' +
          fn.params.map(pattern).join(', ') +
          ') ',
      )
      visit(node.body)
      return
    }
    if (node.type === 'HookDeclaration')
      edits.overwrite(node.range[0], node.range[0] + 4, 'function')
    if (
      node.type === 'EnumDeclaration' ||
      (node.type === 'ExportDefaultDeclaration' &&
        node.declaration.type === 'EnumDeclaration')
    ) {
      const outputs = flow.Transforms.transformEnumSyntax(
        { ...program, body: [node] },
        {},
      ).body
      edits.overwrite(node.range[0], node.range[1], outputs.map(render).join('\n'))
      return
    }
    if (node.type === 'MatchExpression' || node.type === 'MatchStatement') {
      const match = matches.get(node.range[0])
      if (!match) throw Error('Missing the original Flow match location')
      const { parent, key, index } = match
      const prepared = preparedNodes.get(parent.type + ':' + parent.range.join(':'))
      if (!prepared) throw Error('Flow match parent was not retained')
      const expression = index < 0 ? prepared[key] : prepared[key][index]
      edits.overwrite(node.range[0], node.range[1], render(expression))
      return
    }
    if (node.type === 'TypeCastExpression') {
      remove(node.typeAnnotation)
      visit(node.expression)
      return
    }
    if (node.type === 'AsExpression' || node.type === 'AsConstExpression') {
      const cast = tokens
        .slice(after(node.expression.range[1]), after(node.range[1]))
        .find((token: any) => token.value === 'as')
      if (!cast) throw Error('Missing cast token')
      edits.remove(cast.range[0], node.range[1])
      visit(node.expression)
      return
    }
    if (node.type === 'ImportDeclaration' && editSpecifiers(node, 'importKind')) return
    if (node.type === 'ExportNamedDeclaration' && editSpecifiers(node, 'exportKind'))
      return
    const first = node.params?.[0]
    if (first?.type === 'Identifier' && first.name === 'this') {
      const comma = tokens[after(first.range[1])]
      edits.remove(first.range[0], comma?.value === ',' ? comma.range[1] : first.range[1])
    }
    if (node.implements?.length) {
      const start = after(node.implements[0].range[0])
      const marker = tokens[start - 1]
      if (marker?.value !== 'implements') throw Error('Missing class implements token')
      edits.remove(marker.range[0], node.implements.at(-1).range[1])
    }
    const annotation = node.typeAnnotation
    if (node.optional && annotation?.range) {
      const question = tokens[after(annotation.range[0]) - 1]
      if (question?.value === '?') remove(question)
    }
    for (const field of typeFields) remove(node[field])
    for (const field of keys[node.type] ?? []) {
      if (field === 'implements' || typeFields.includes(field)) continue
      const value = node[field]
      if (Array.isArray(value)) {
        for (const child of value)
          if (child?.type && !(child === first && first?.name === 'this')) visit(child)
      } else if (value?.type) visit(value)
    }
  }
  visit(program)
  for (const { name, implementation, before } of forwardRefs.values()) {
    edits.appendLeft(
      before,
      'const ' + name + ' = React.forwardRef(' + implementation + ');\n',
    )
  }
  return edits
}
