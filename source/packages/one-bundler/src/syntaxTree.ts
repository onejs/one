import { parseShader } from './shaderSyntax'

// typed ESTree helpers over Bun's in-process syntax tree, shared by the source passes.

export type Node = { type: string; start: number; end: number } & Record<string, unknown>

export function isNode(value: unknown): value is Node {
  return (
    typeof value === 'object' &&
    value !== null &&
    'type' in value &&
    typeof value.type === 'string' &&
    'start' in value &&
    typeof value.start === 'number'
  )
}

export function child(node: Node, key: string) {
  const value = node[key]
  return isNode(value) ? value : undefined
}

export function children(node: Node, key: string): Node[] {
  const value = node[key]
  return Array.isArray(value) ? value.filter(isNode) : []
}

export function text(node: Node, key: string) {
  const value = node[key]
  return typeof value === 'string' ? value : undefined
}

export function parseProgram(source: string, path: string) {
  const program = parseShader(source, path)
  if (!isNode(program) || program.type !== 'Program')
    throw new Error(`no syntax tree for ${path}`)
  return program
}

export const functionTypes = new Set([
  'FunctionDeclaration',
  'FunctionExpression',
  'ArrowFunctionExpression',
])

// wrappers around a runtime expression, the only type-level nodes read for references
export const expressionWrappers = new Set([
  'TSAsExpression',
  'TSSatisfiesExpression',
  'TSNonNullExpression',
  'TSTypeAssertion',
  'TSInstantiationExpression',
])

const skipKeys = new Set(['type', 'start', 'end', 'range', 'loc'])

export function* childNodes(node: Node): Generator<[string, Node]> {
  for (const key in node) {
    if (skipKeys.has(key)) continue
    const value = node[key]
    if (Array.isArray(value)) {
      for (const item of value) if (isNode(item)) yield [key, item]
    } else if (isNode(value)) yield [key, value]
  }
}

export function isTypeNode(node: Node) {
  return node.type.startsWith('TS') && !expressionWrappers.has(node.type)
}

// pre-order visit of runtime syntax; return false to skip a subtree
export function visit(
  node: Node,
  enter: (node: Node, parent: Node | undefined) => boolean | void,
  parent?: Node,
) {
  if (enter(node, parent) === false) return
  for (const [, next] of childNodes(node)) if (!isTypeNode(next)) visit(next, enter, node)
}
