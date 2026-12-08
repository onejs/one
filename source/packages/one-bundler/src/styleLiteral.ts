import type { Node } from './oxc'

export type Literal = string | number | boolean | null | Literal[] | StyleObject
type StyleObject = { [key: string]: Literal }
export type LiteralResolver = (
  node: Extract<Node, { type: 'Identifier' }>,
) => Literal | undefined

function propertyKey(property: Extract<Node, { type: 'Property' }>): string | undefined {
  if (property.computed) return
  if (property.key.type === 'Identifier') return property.key.name
  if (property.key.type === 'Literal' && typeof property.key.value === 'string')
    return property.key.value
}

export function styleLiteral(
  node: Node | null,
  resolve?: LiteralResolver,
): Literal | undefined {
  if (
    node?.type === 'TSAsExpression' ||
    node?.type === 'TSSatisfiesExpression' ||
    node?.type === 'ParenthesizedExpression'
  )
    return styleLiteral(node.expression, resolve)
  if (node?.type === 'Identifier') return resolve?.(node)
  if (node?.type === 'Literal') {
    const value = node.value
    if (
      value === null ||
      typeof value === 'string' ||
      typeof value === 'number' ||
      typeof value === 'boolean'
    )
      return value
  }
  if (node?.type === 'TemplateLiteral') {
    let text = ''
    for (let i = 0; i < node.quasis.length; i++) {
      const cooked = node.quasis[i]!.value.cooked
      if (cooked === null) return
      text += cooked
      if (i < node.expressions.length) {
        const part = styleLiteral(node.expressions[i]!, resolve)
        if (
          typeof part !== 'string' &&
          typeof part !== 'number' &&
          typeof part !== 'boolean'
        )
          return
        text += String(part)
      }
    }
    return text
  }
  if (
    node?.type === 'UnaryExpression' &&
    node.operator === '-' &&
    node.argument.type === 'Literal' &&
    typeof node.argument.value === 'number'
  )
    return -node.argument.value
  if (node?.type === 'MemberExpression' && !node.optional) {
    const target = styleLiteral(node.object, resolve)
    if (!target || typeof target !== 'object') return
    let key: string | number | undefined
    if (!node.computed) {
      if (node.property.type !== 'Identifier') return
      key = node.property.name
    } else {
      const resolved = styleLiteral(node.property, resolve)
      if (typeof resolved !== 'string' && typeof resolved !== 'number') return
      key = resolved
    }
    if (Array.isArray(target)) {
      const index = typeof key === 'number' ? key : Number(key)
      if (!Number.isInteger(index) || index < 0 || index >= target.length) return
      return target[index]
    }
    const name = String(key)
    if (name === '__proto__' || !Object.hasOwn(target, name)) return
    return target[name]
  }
  if (node?.type === 'ArrayExpression') {
    const items: Literal[] = []
    for (const element of node.elements) {
      const value = styleLiteral(element, resolve)
      if (value === undefined) return
      items.push(value)
    }
    return items
  }
  if (node?.type !== 'ObjectExpression') return
  const entries = new Map<string, Literal>()
  for (const property of node.properties) {
    if (property.type === 'SpreadElement') {
      const spread = styleLiteral(property.argument, resolve)
      if (!spread || typeof spread !== 'object' || Array.isArray(spread)) return
      for (const [key, value] of Object.entries(spread)) {
        if (key === '__proto__') return
        entries.set(key, value)
      }
      continue
    }
    if (property.type !== 'Property' || property.kind !== 'init' || property.method)
      return
    const key = propertyKey(property)
    if (key === undefined || key === '__proto__' || entries.has(key)) return
    const value = styleLiteral(property.value, resolve)
    if (value === undefined) return
    entries.set(key, value)
  }
  return Object.fromEntries(entries)
}
