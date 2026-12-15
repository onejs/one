import {
  generate,
  ident,
  lexer,
  List,
  parse,
  tokenize,
  tokenTypes,
  walk,
  type CssNode,
} from 'css-tree'
import type { StylesheetAnalysis } from '@one/bundler/css-syntax'

export function scanStylesheet(source: string): StylesheetAnalysis {
  const declarations: StylesheetAnalysis[0][number][] = []
  const rules: StylesheetAnalysis[1][number][] = []
  const syntax: StylesheetAnalysis[3][number][] = []
  const diagnostics: StylesheetAnalysis[4][number][] = []
  const ascii = Buffer.byteLength(source) === source.length
  const offset = (index: number) =>
    ascii ? index : Buffer.byteLength(source.slice(0, index))
  const sheet = parse(source, {
    positions: true,
    parseCustomProperty: true,
    onParseError({ offset, line, message }) {
      const lineStart = source.slice(0, offset).search(/[^\r\n\f]*$/)
      diagnostics.push([
        line - 1,
        Buffer.byteLength(source.slice(lineStart, offset)) + 1,
        message,
      ])
    },
  })
  if (sheet.type !== 'StyleSheet') throw new Error('expected a stylesheet')
  let joinable = true
  let descriptors = 0
  walk(sheet, {
    enter(node: CssNode) {
      const position = offset(node.loc?.start.offset ?? 0)
      if (node.type === 'Atrule') {
        syntax.push([position, 0, node.name])
        if (/^(?:property|font-face|counter-style|page)$/i.test(node.name)) descriptors++
        if (/^(?:import|namespace)$/i.test(node.name)) joinable = false
      } else if (node.type === 'Url') {
        if (!/^(?:[/#]|[a-z][a-z\d+.-]*:)/i.test(node.value)) joinable = false
      } else if (
        node.type === 'PseudoClassSelector' ||
        node.type === 'PseudoElementSelector'
      ) {
        const kind =
          node.type === 'PseudoElementSelector' || /^(?:before|after)$/i.test(node.name)
            ? 2
            : 1
        syntax.push([position, kind, node.name])
      } else if (
        (node.type === 'Combinator' && ![' ', '>', '+', '~'].includes(node.name)) ||
        (node.type === 'TypeSelector' && node.name.includes('|'))
      ) {
        syntax.push([position, 3, node.name])
      } else if (node.type === 'Declaration' && node.value.loc) {
        const { start, end } = node.value.loc
        const value = source.slice(start.offset, end.offset)
        const tokens: StylesheetAnalysis[0][number][4][number][] = []
        if (/-apple-system-|\\/i.test(value))
          tokenize(value, (kind, from, to) => {
            if (kind === tokenTypes.Ident)
              tokens.push([
                offset(start.offset + from),
                offset(start.offset + to),
                ident.decode(value.slice(from, to)),
              ])
          })
        const name = node.property.toLowerCase()
        const grammar = descriptors
          ? 0
          : !lexer.getProperty(name)
            ? 1
            : lexer.matchProperty(name, node.value).error?.name === 'SyntaxMatchError'
              ? 2
              : 3
        declarations.push([
          node.property,
          position,
          offset(start.offset),
          offset(end.offset),
          tokens,
          grammar,
        ])
      }
    },
    leave(node: CssNode) {
      if (
        node.type === 'Atrule' &&
        /^(?:property|font-face|counter-style|page)$/i.test(node.name)
      )
        descriptors--
    },
  })
  for (const rule of sheet.children) {
    if (!rule.loc) continue
    const plainRule = (node: CssNode) =>
      node.type === 'Rule' &&
      !node.block.children.some((child) => child.type !== 'Declaration')
    const declarationsOnly =
      plainRule(rule) ||
      (rule.type === 'Atrule' &&
        rule.block &&
        ((rule.name === 'media' &&
          !rule.block.children.some((child) => !plainRule(child))) ||
          (rule.name === 'property' &&
            !rule.block.children.some((child) => child.type !== 'Declaration'))))
    rules.push([
      offset(rule.loc.start.offset),
      offset(rule.loc.end.offset),
      Boolean(declarationsOnly),
    ])
  }
  return [declarations, rules, joinable, syntax, diagnostics]
}

function schemeFallback(node: CssNode, name: string) {
  if (node.type !== 'Function' || node.name !== 'var') return
  const [ident, comma, fallback] = node.children
  if (
    ident?.type === 'Identifier' &&
    ident.name === name &&
    comma?.type === 'Operator' &&
    comma.value === ',' &&
    fallback?.type === 'Value'
  ) {
    return fallback.children
  }
}

// bun's replacement selects the scheme on the root instead of the element
export function webSchemeColors(source: string) {
  if (!source.includes('--buncss-light')) return source
  const sheet = parse(source, { parseCustomProperty: true })
  let restored = false
  walk(sheet, {
    visit: 'Function',
    reverse: true,
    leave(node, item, list) {
      const light = schemeFallback(node, '--buncss-light')
      if (!light) return
      let next = item.next
      if (next?.data.type === 'WhiteSpace') next = next.next
      const dark = next && schemeFallback(next.data, '--buncss-dark')
      if (!dark || !next) return
      const children = new List<CssNode>().fromArray([
        ...light,
        { type: 'Operator', value: ',' },
        ...dark,
      ])
      if (item.next !== next && item.next) list.remove(item.next)
      list.remove(next)
      item.data = { type: 'Function', name: 'light-dark', children }
      restored = true
    },
  })
  return restored ? generate(sheet) : source
}
