import { generate, type CssNode } from 'css-tree'
import { compileCSSMediaList } from './css-query-compiler'
import { instruction, QueryFeature, type QueryInstruction } from './css-query-encode'
import { parseCss } from './dom-css-tree'

export function parseMediaQueryWithCssTree(query: string): {
  media: string
  code: readonly QueryInstruction[]
} {
  const list = parseCss(query, { context: 'mediaQueryList' })
  const code = compileCSSMediaList(list)
  return {
    media: list && code ? serializeList(list) : 'not all',
    code: code ?? [instruction(QueryFeature.False)],
  }
}

// CSSOM's serialization: lowercase keywords, a space after a feature's colon
function serializeList(list: CssNode) {
  if (list.type !== 'MediaQueryList') return generate(list)
  return list.children.toArray().map(serializeQuery).join(', ')
}

function serializeQuery(query: CssNode): string {
  if (query.type !== 'MediaQuery') return generate(query)
  const parts: string[] = []
  if (query.modifier) parts.push(query.modifier.toLowerCase())
  if (query.mediaType) parts.push(query.mediaType.toLowerCase())
  if (query.condition) {
    if (parts.length) parts.push('and')
    parts.push(serializeCondition(query.condition))
  }
  return parts.join(' ')
}

function serializeCondition(condition: CssNode): string {
  if (condition.type !== 'Condition') return serializePart(condition)
  return condition.children.toArray().map(serializePart).join(' ')
}

function serializePart(node: CssNode): string {
  switch (node.type) {
    case 'Condition':
      return `(${serializeCondition(node)})`
    case 'Feature':
      return node.value
        ? `(${node.name.toLowerCase()}: ${serializeValue(node.value)})`
        : `(${node.name.toLowerCase()})`
    case 'FeatureRange':
      return `(${[
        node.left,
        node.leftComparison,
        node.middle,
        node.rightComparison,
        node.right,
      ]
        .filter((part) => part !== null && part !== undefined)
        .map((part) => (typeof part === 'string' ? part : serializeValue(part)))
        .join(' ')})`
    case 'Identifier':
      return node.name.toLowerCase()
    default:
      return generate(node)
  }
}

function serializeValue(value: CssNode): string {
  switch (value.type) {
    case 'Dimension':
      return `${Number(value.value)}${value.unit.toLowerCase()}`
    case 'Number':
      return String(Number(value.value))
    case 'Identifier':
      return value.name.toLowerCase()
    case 'Ratio':
      return `${serializeValue(value.left)} / ${value.right ? serializeValue(value.right) : 1}`
    default:
      return generate(value)
  }
}
