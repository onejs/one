import { parseSync } from '@one/bundler/oxc'
// rewrites tamagui layout and text elements as plain elements styled with
// style() pieces: YStack, XStack and View become a div, Text and SizableText a
// span. an element's fixed props become one piece at module scope, built on the
// app's base pieces (layoutBaseModule), and props computed at render stay in
// its inline style. an element converts only when every prop maps exactly,
// through the config's shorthands and tokens, onto the theme variables from
// tamaguiTheme.ts; any other element stays on tamagui and is reported with the
// prop that held it.
import { SourceEdits } from '@one/bundler/source-edits'
import { unitless } from '../style/unitless'

export type StyleCompat = 'web' | 'legacy' | 'react-native'

export type LayoutConfig = {
  shorthands: Record<string, string>
  // tamagui's token category for a style prop: space, size, radius, zIndex,
  // color, or a font part
  tokenCategory: (prop: string) => string | undefined
  viewStyleProps: Set<string>
  textStyleProps: Set<string>
  unitless: Set<string>
  // the props tamagui folds into one transform
  transformProps: Set<string>
  // token group, then key, to its variable name
  tokens: Record<string, Record<string, string>>
  themeKeys: Set<string>
  // the default font's family variable, and part then key to a variable name
  font: { name: string; family: string; scales: Record<string, Record<string, string>> }
  // each other font to its family variable, or undefined when its steps differ
  // from the default font's and so cannot share the type scale
  fonts: Record<string, string | undefined>
  styleCompat: StyleCompat
  defaultPosition: string
  // the app module holding the base pieces, as layoutBaseModule writes it
  baseModule: string
}

type LayoutResult = {
  code: string
  converted: number
  // the reason an element stayed on tamagui, and how often
  skipped: Map<string, number>
}

type Kind = 'view' | 'text'
type Element = {
  kind: Kind
  base: Record<string, string | number>
  tag: string
  // the base piece, and the word a piece made from this element is named with
  piece: string
  noun: string
  sized?: boolean
}

const ELEMENTS: Record<string, Element> = {
  View: { kind: 'view', tag: 'div', piece: 'column', noun: 'Box', base: {} },
  YStack: { kind: 'view', tag: 'div', piece: 'column', noun: 'Column', base: {} },
  XStack: { kind: 'view', tag: 'div', piece: 'row', noun: 'Row', base: {} },
  Text: { kind: 'text', tag: 'span', piece: 'text', noun: 'Text', base: {} },
  SizableText: {
    kind: 'text',
    tag: 'span',
    piece: 'textSize',
    noun: 'Text',
    base: {},
    sized: true,
  },
  Paragraph: {
    kind: 'text',
    tag: 'p',
    piece: 'textSize',
    noun: 'Paragraph',
    base: { userSelect: 'auto', WebkitUserSelect: 'auto', whiteSpace: 'normal' },
    sized: true,
  },
}

const TAMAGUI_SOURCES = new Set([
  'tamagui',
  '@tamagui/core',
  '@tamagui/web',
  '@tamagui/stacks',
  '@tamagui/text',
])

// the attributes that pass through as they are
const PASSTHROUGH = /^(key|id|role|children|aria-[a-z-]+|data-[a-z-]+)$/
const DOM_ATTRIBUTE_NAMES = new Map([
  ['testID', 'data-testid'],
  ['accessibilityLabel', 'aria-label'],
  ['accessibilityRole', 'role'],
  ['accessibilityHint', 'aria-description'],
  ['onPress', 'onClick'],
])

// the properties tamagui writes on web for a prop react's style lacks or that it prefixes
const WEB_PROPERTIES: Record<string, string[]> = {
  marginHorizontal: ['marginLeft', 'marginRight'],
  marginVertical: ['marginTop', 'marginBottom'],
  paddingHorizontal: ['paddingLeft', 'paddingRight'],
  paddingVertical: ['paddingTop', 'paddingBottom'],
  paddingStart: ['paddingInlineStart'],
  paddingEnd: ['paddingInlineEnd'],
  marginStart: ['marginInlineStart'],
  marginEnd: ['marginInlineEnd'],
  borderStartWidth: ['borderInlineStartWidth'],
  borderEndWidth: ['borderInlineEndWidth'],
  borderStartColor: ['borderInlineStartColor'],
  borderEndColor: ['borderInlineEndColor'],
  borderStartStyle: ['borderInlineStartStyle'],
  borderEndStyle: ['borderInlineEndStyle'],
  borderTopStartRadius: ['borderStartStartRadius'],
  borderTopEndRadius: ['borderStartEndRadius'],
  borderBottomStartRadius: ['borderEndStartRadius'],
  borderBottomEndRadius: ['borderEndEndRadius'],
  start: ['insetInlineStart'],
  end: ['insetInlineEnd'],
  userSelect: ['userSelect', 'WebkitUserSelect'],
  backgroundClip: ['backgroundClip', 'WebkitBackgroundClip'],
  backdropFilter: ['backdropFilter', 'WebkitBackdropFilter'],
}

// tamagui writes these as pseudo-element or caret rules, which a piece cannot hold
const RULE_ONLY = new Set([
  'placeholderTextColor',
  'selectionColor',
  'cursorColor',
  'selectionHandleColor',
])

// tamagui's state conditions in a string value, as style() names them
const STATES: Record<string, string> = {
  press: 'active',
  hover: 'hover',
  focus: 'focus',
  focusVisible: 'focus-visible',
  'focus-visible': 'focus-visible',
  focusWithin: 'focus-within',
  'focus-within': 'focus-within',
  disabled: 'disabled',
}

// a declaration that restates css's initial value on a div
const INITIAL: Record<string, string> = {
  alignItems: 'stretch',
  flexBasis: 'auto',
  position: 'static',
}

// flex 1, the way the config's style compat spells it
const FILL = 'fill'

const SINGLE_LINE = {
  display: 'block',
  maxWidth: '100%',
  overflow: 'hidden',
  textOverflow: 'ellipsis',
  whiteSpace: 'nowrap',
}

// each part of the font's scale a sized text takes at its size, under its own prop
const FONT_PARTS = [
  ['size', 'fontSize'],
  ['lineHeight', 'lineHeight'],
  ['weight', 'fontWeight'],
  ['letterSpacing', 'letterSpacing'],
  ['transform', 'textTransform'],
  ['style', 'fontStyle'],
  ['color', 'color'],
] as const

class Unsupported extends Error {}

// a fixed value: one css value, or one per state
type Fixed = string | number | Record<string, string | number>

function viewBase(config: LayoutConfig): Record<string, string | number> {
  return {
    display: 'flex',
    alignItems: 'stretch',
    flexDirection: 'column',
    flexBasis: 'auto',
    boxSizing: 'border-box',
    position: config.defaultPosition,
    minHeight: 0,
    minWidth: 0,
    flexShrink: 0,
  }
}

const TEXT_BASE: Record<string, string | number> = {
  display: 'inline',
  boxSizing: 'border-box',
  wordWrap: 'break-word',
  whiteSpace: 'pre-wrap',
  margin: 0,
}

function quote(value: string | number) {
  return typeof value === 'number'
    ? String(value)
    : `'${value.replace(/\\/g, '\\\\').replace(/'/g, "\\'")}'`
}

function key(name: string) {
  return /^([A-Za-z_$][\w$]*|\d+)$/.test(name) ? name : quote(name)
}

function objectSource(entries: Iterable<[string, Fixed]>, indent = ''): string {
  const lines = Array.from(entries, ([name, value]) => {
    const css =
      typeof value === 'object'
        ? `{ ${Object.entries(value)
            .map(([state, part]) => `${key(state)}: ${quote(part)}`)
            .join(', ')} }`
        : quote(value)
    return `${key(name)}: ${css}`
  })
  const flat = `{ ${lines.join(', ')} }`
  if (flat.length <= 60) return flat
  return `{\n${lines.map((line) => `${indent}  ${line},`).join('\n')}\n${indent}}`
}

// four sides that pair up read better as the shorthand, which style() splits again
function collapseBox(fixed: Map<string, Fixed>, box: 'padding' | 'margin') {
  const [top, right, bottom, left] = ['Top', 'Right', 'Bottom', 'Left'].map((side) =>
    fixed.get(box + side),
  )
  if (top === undefined || typeof top === 'object' || top !== bottom) return fixed
  if (right === undefined || typeof right === 'object' || right !== left) return fixed
  const css = (value: string | number) =>
    typeof value === 'number' ? `${value}px` : value
  const out = new Map<string, Fixed>()
  for (const [property, value] of fixed) {
    if (
      !property.startsWith(box) ||
      !/^(Top|Right|Bottom|Left)$/.test(property.slice(box.length))
    )
      out.set(property, value)
    else if (!out.has(box))
      out.set(box, top === right ? top : `${css(top)} ${css(right)}`)
  }
  return out
}

// the base pieces every converted element starts from: tamagui's view and text
// defaults and its type scale. the app keeps this module and imports it by the
// config's baseModule name.
export function layoutBaseModule(config: LayoutConfig): string {
  const view = Object.entries(viewBase(config)).filter(
    ([name, value]) => INITIAL[name] !== value,
  )
  const steps = Object.keys(config.font.scales.size ?? {}).map((size) => {
    const parts = FONT_PARTS.flatMap(([part, property]): [string, Fixed][] => {
      const variable = config.font.scales[part]?.[size]
      return variable ? [[property, `var(--${variable})`]] : []
    })
    return `  ${key(size)}: style(sized, ${objectSource(parts, '  ')}),`
  })
  return `import { style } from 'one'

// a flex column that keeps its own size and lets its content shrink
export const column = style(${objectSource(view)})

export const row = style(column, { flexDirection: 'row' })

export const text = style(${objectSource(Object.entries(TEXT_BASE))})

// takes the free space along its parent's axis
export const ${FILL} = style(${objectSource(expandFlex(1, config.styleCompat))})

// one line, cut with an ellipsis
export const singleLine = style(${objectSource(Object.entries(SINGLE_LINE))})

const sized = style(text, ${objectSource([
    ['fontFamily', `var(--${config.font.family})`],
    ['color', 'var(--color)'],
  ])})

// text at each step of the type scale
export const textSize = {
${steps.join('\n')}
}
`
}

function expandFlex(value: number, compat: StyleCompat): [string, string | number][] {
  if (value === -1)
    return [
      ['flexGrow', 0],
      ['flexShrink', 1],
      ['flexBasis', 'auto'],
    ]
  if (compat === 'legacy')
    return [
      ['flexGrow', value],
      ['flexShrink', 1],
      ['flexBasis', 'auto'],
    ]
  if (compat === 'react-native') {
    if (value > 0)
      return [
        ['flexGrow', value],
        ['flexShrink', 0],
        ['flexBasis', 0],
      ]
    if (value === 0)
      return [
        ['flexGrow', 0],
        ['flexShrink', 0],
        ['flexBasis', 'auto'],
      ]
    return [
      ['flexGrow', 0],
      ['flexShrink', -value],
      ['flexBasis', 'auto'],
    ]
  }
  if (value < 0) return [['flex', value]]
  return [
    ['flexGrow', value],
    ['flexShrink', 1],
    ['flexBasis', 0],
  ]
}

// tamagui's configuredValue: a string names a token, theme key or font step,
// with or without a $, and an optional /opacity; anything else is css as written
function resolveValue(config: LayoutConfig, prop: string, raw: string): string {
  // media and platform conditions in a value, as in md:none, stay on tamagui
  if (raw.includes(':')) throw new Unsupported(`conditional value ${prop}=${raw}`)
  let name = raw
  let opacity: number | undefined
  const slash = raw.lastIndexOf('/')
  if (slash > 0) {
    const amount = Number(raw.slice(slash + 1))
    if (amount % 1 === 0 && amount >= 0 && amount <= 100) {
      name = raw.slice(0, slash)
      opacity = amount
    }
  }
  const edge = /^safe-area-(top|right|bottom|left)$/.exec(name)?.[1]
  if (edge) return `env(safe-area-inset-${edge})`
  let token = name.startsWith('$') ? name.slice(1) : name
  const category = config.tokenCategory(prop)
  let variable: string | undefined
  if (prop === 'fontFamily') {
    if (token === config.font.name) variable = config.font.family
    else if (token in config.fonts) {
      variable = config.fonts[token]
      if (!variable) throw new Unsupported(`font ${raw}`)
    }
  } else if (
    prop.startsWith('font') ||
    prop === 'lineHeight' ||
    prop === 'letterSpacing'
  ) {
    const part = prop === 'fontSize' ? 'size' : prop === 'fontWeight' ? 'weight' : prop
    variable = config.font.scales[part]?.[token]
  } else {
    const dot = token.indexOf('.')
    if (dot !== -1) {
      const prefix = token.slice(0, dot)
      if (!category || prefix === category || prefix === 'color')
        token = token.slice(dot + 1)
    }
    variable = category ? config.tokens[category]?.[token] : undefined
    if (!variable && (category || !/^[0-9+\-.]/.test(token))) {
      if (config.themeKeys.has(token)) variable = token
      else if (!category)
        variable = config.tokens.space?.[token] ?? config.tokens.color?.[token]
    }
  }
  if (!variable) {
    // tamagui also resolves tokens inside a compound value; those stay on tamagui
    if (/[\s(,$]/.test(raw) && !/^[a-z-]+\([^$\s]*\)$/.test(raw))
      throw new Unsupported(`compound value ${prop}=${raw}`)
    return raw
  }
  const css = `var(--${variable})`
  return opacity === undefined
    ? css
    : `color-mix(in srgb, ${css} ${opacity}%, transparent)`
}

// tamagui and style() each add px to a number unless the property is unitless.
// where the two lists disagree the unit is written out
function numberValue(
  config: LayoutConfig,
  prop: string,
  property: string,
  value: number,
) {
  const bare = config.unitless.has(prop)
  if (bare === unitless.has(property)) return value
  return bare ? String(value) : `${value}px`
}

function styleEntries(
  config: LayoutConfig,
  prop: string,
  value: string | number,
): [string, string | number][] {
  const resolved = typeof value === 'string' ? resolveValue(config, prop, value) : value
  if (prop === 'flex') {
    if (typeof resolved !== 'number') throw new Unsupported('flex')
    return expandFlex(resolved, config.styleCompat)
  }
  if (RULE_ONLY.has(prop)) throw new Unsupported(`prop ${prop}`)
  if (prop === 'pointerEvents' && (resolved === 'box-none' || resolved === 'box-only')) {
    throw new Unsupported(`pointerEvents=${resolved}`)
  }
  return (WEB_PROPERTIES[prop] ?? [prop]).map((property) => [
    property,
    typeof resolved === 'number'
      ? numberValue(config, prop, property, resolved)
      : resolved,
  ])
}

// a literal value, which may name states in tamagui's string syntax: color2 press:color3
function fixedEntries(
  config: LayoutConfig,
  prop: string,
  value: string | number,
): [string, Fixed][] {
  if (typeof value === 'number' || !/(^|\s)[A-Za-z-]+:\S/.test(value))
    return styleEntries(config, prop, value)
  const byState = new Map<string, string[]>()
  for (const token of value.trim().split(/\s+/)) {
    const match = /^([A-Za-z-]+):(.+)$/.exec(token)
    const state = match ? STATES[match[1]] : 'default'
    if (!state) throw new Unsupported(`conditional value ${prop}=${value}`)
    byState.set(state, [...(byState.get(state) ?? []), match ? match[2] : token])
  }
  const out = new Map<string, Record<string, string | number>>()
  for (const [state, tokens] of byState) {
    for (const [property, css] of styleEntries(config, prop, tokens.join(' '))) {
      out.set(property, { ...out.get(property), [state]: css })
    }
  }
  return [...out]
}

type Node = { type: string; start: number; end: number; [key: string]: unknown }

function isNode(value: unknown): value is Node {
  return (
    typeof value === 'object' &&
    value !== null &&
    'type' in value &&
    typeof value.type === 'string'
  )
}

function child(node: Node, name: string): Node | undefined {
  const value = node[name]
  return isNode(value) ? value : undefined
}

function children(node: Node, name: string): Node[] {
  const value = node[name]
  return Array.isArray(value) ? value.filter(isNode) : []
}

function attributeExpression(attribute: Node) {
  const value = child(attribute, 'value')
  return value?.type === 'JSXExpressionContainer' ? child(value, 'expression') : value
}

function literalValue(expression: Node | undefined): string | number | undefined {
  if (
    expression?.type === 'Literal' &&
    (typeof expression.value === 'number' || typeof expression.value === 'string')
  ) {
    return expression.value
  }
  if (
    expression?.type === 'UnaryExpression' &&
    expression.operator === '-' &&
    child(expression, 'argument')?.type === 'Literal'
  ) {
    const argument = child(expression, 'argument')
    if (typeof argument?.value === 'number') return -argument.value
  }
  return undefined
}

// a bare attribute or one set to a boolean literal
function booleanValue(attribute: Node): boolean | undefined {
  if (attribute.value === null || attribute.value === undefined) return true
  const expression = attributeExpression(attribute)
  return expression?.type === 'Literal' && typeof expression.value === 'boolean'
    ? expression.value
    : undefined
}

// an expression that can only produce a number: arithmetic, a Math call, the
// hairline width or a module constant holding one. a number is never a token,
// so tamagui passes it through as written
function isNumeric(node: Node | undefined, constants: Set<string>): boolean {
  if (!node) return false
  if (node.type === 'Literal') return typeof node.value === 'number'
  if (node.type === 'ParenthesizedExpression')
    return isNumeric(child(node, 'expression'), constants)
  if (node.type === 'UnaryExpression') return node.operator === '-'
  if (node.type === 'Identifier')
    return typeof node.name === 'string' && constants.has(node.name)
  if (node.type === 'ConditionalExpression')
    return (
      isNumeric(child(node, 'consequent'), constants) &&
      isNumeric(child(node, 'alternate'), constants)
    )
  if (node.type === 'BinaryExpression') {
    const operator = node.operator
    if (operator === '-' || operator === '*' || operator === '/' || operator === '%')
      return true
    const left = child(node, 'left')
    const right = child(node, 'right')
    const text = (side: Node | undefined) =>
      side?.type === 'TemplateLiteral' ||
      (side?.type === 'Literal' && typeof side.value === 'string')
    return (
      operator === '+' &&
      !text(left) &&
      !text(right) &&
      (isNumeric(left, constants) || isNumeric(right, constants))
    )
  }
  const callee = node.type === 'CallExpression' ? child(node, 'callee') : node
  if (callee?.type !== 'MemberExpression') return false
  const object = child(callee, 'object')
  const property = child(callee, 'property')
  if (object?.type !== 'Identifier' || property?.type !== 'Identifier') return false
  return node.type === 'CallExpression'
    ? object.name === 'Math'
    : object.name === 'StyleSheet' && property.name === 'hairlineWidth'
}

function contains(node: Node, type: string): boolean {
  if (node.type === type) return true
  return Object.values(node).some((value) =>
    Array.isArray(value)
      ? value.some((nested) => isNode(nested) && contains(nested, type))
      : isNode(value) && contains(value, type),
  )
}

function conditionalStyle(
  config: LayoutConfig,
  prop: string,
  expression: Node | undefined,
  source: string,
  stringify = false,
): [string, string][] | undefined {
  if (expression?.type === 'TemplateLiteral') {
    const substitutions = children(expression, 'expressions')
    const quasis = children(expression, 'quasis')
    if (substitutions.length !== 1 || quasis.length !== 2) return undefined
    const empty = quasis.every(
      ({ value }) =>
        value && typeof value === 'object' && 'cooked' in value && value.cooked === '',
    )
    if (!empty) return undefined
    return conditionalStyle(config, prop, substitutions[0], source, true)
  }
  if (expression?.type !== 'ConditionalExpression') return undefined
  const test = child(expression, 'test')
  if (!test) return undefined
  const branch = (value: Node | undefined): [string, string][] | undefined => {
    const literal = literalValue(value)
    if (literal === undefined)
      return conditionalStyle(config, prop, value, source, stringify)
    return styleEntries(config, prop, stringify ? String(literal) : literal).map(
      ([property, css]) => [property, quote(css)],
    )
  }
  const yes = branch(child(expression, 'consequent'))
  const no = branch(child(expression, 'alternate'))
  if (!yes || !no || yes.length !== no.length) return undefined
  if (yes.some(([property], index) => property !== no[index][0])) return undefined
  // don't duplicate a condition that might execute code.
  if (yes.length > 1 && test.type !== 'Identifier') return undefined
  const condition = source.slice(test.start, test.end)
  return yes.map(([property, value], index) => [
    property,
    `${condition} ? ${value} : ${no[index][1]}`,
  ])
}

// a prop computed at render, as inline style entries
function computedStyle(
  config: LayoutConfig,
  prop: string,
  expression: Node | undefined,
  source: string,
  constants: Set<string>,
): [string, string][] | undefined {
  const conditional = conditionalStyle(config, prop, expression, source)
  if (conditional) return conditional
  if (!expression || prop === 'flex' || !isNumeric(expression, constants))
    return undefined
  const properties = WEB_PROPERTIES[prop] ?? [prop]
  if (properties.some((property) => config.unitless.has(prop) !== unitless.has(property)))
    return undefined
  // don't write a call twice.
  if (properties.length > 1 && contains(expression, 'CallExpression')) return undefined
  const text = source.slice(expression.start, expression.end)
  return properties.map((property) => [property, text])
}

type Converted = {
  attributes: string[]
  // the base pieces, then the element's own fixed style
  pieces: string[]
  fixed: Map<string, Fixed>
  inline: string[]
  // the first literal test id, which names the piece
  label?: string
}

function convertElement(
  config: LayoutConfig,
  source: string,
  element: Element,
  opening: Node,
  constants: Set<string>,
): Converted {
  const fixed = new Map<string, Fixed>(Object.entries(element.base))
  const inline: string[] = []
  const attributes: string[] = []
  const emitted = new Map<string, string>()
  let label: string | undefined
  let styleSpread: string | undefined
  let size: string | undefined
  let singleLine = false
  let tail = false
  let accessible = false
  let fill = false
  const allowed = element.kind === 'view' ? config.viewStyleProps : config.textStyleProps
  for (const attribute of children(opening, 'attributes')) {
    if (attribute.type !== 'JSXAttribute') throw new Unsupported('spread props')
    const nameNode = child(attribute, 'name')
    const name =
      nameNode?.type === 'JSXIdentifier' && typeof nameNode.name === 'string'
        ? nameNode.name
        : undefined
    if (!name || !nameNode) throw new Unsupported('namespaced prop')
    const domName = DOM_ATTRIBUTE_NAMES.get(name) ?? name
    if (domName === 'onClick' || PASSTHROUGH.test(domName)) {
      const value = source.slice(nameNode.end, attribute.end)
      const earlier = emitted.get(domName)
      // the same value under tamagui's name and the web's is one attribute
      if (earlier === value) continue
      if (earlier !== undefined) throw new Unsupported(`duplicate attribute ${domName}`)
      emitted.set(domName, value)
      attributes.push(domName + value)
      if (domName === 'data-testid') {
        const id = literalValue(attributeExpression(attribute))
        if (typeof id === 'string') label = id
      }
      continue
    }
    if (name === 'accessible') {
      if (booleanValue(attribute) !== true) throw new Unsupported('prop accessible')
      accessible = true
      continue
    }
    if (name === 'style') {
      const inner = attributeExpression(attribute)
      if (inner?.type !== 'ObjectExpression') throw new Unsupported('style expression')
      styleSpread = source.slice(inner.start, inner.end)
      continue
    }
    if (element.sized && name === 'size') {
      const value = literalValue(attributeExpression(attribute))
      if (typeof value !== 'string') throw new Unsupported('size expression')
      size = value.replace(/^\$/, '')
      continue
    }
    if (element.kind === 'text' && name === 'numberOfLines') {
      if (literalValue(attributeExpression(attribute)) !== 1)
        throw new Unsupported('numberOfLines other than 1')
      singleLine = true
      continue
    }
    if (element.kind === 'text' && name === 'ellipsizeMode') {
      if (literalValue(attributeExpression(attribute)) !== 'tail')
        throw new Unsupported('ellipsizeMode other than tail')
      tail = true
      continue
    }
    if (element.kind === 'text' && name === 'selectable') {
      const selectable = booleanValue(attribute)
      if (selectable === undefined) throw new Unsupported('expression selectable')
      for (const [property, css] of styleEntries(
        config,
        'userSelect',
        selectable ? 'text' : 'none',
      ))
        fixed.set(property, css)
      continue
    }
    const prop = config.shorthands[name] ?? name
    if (!allowed.has(prop) && !(prop in WEB_PROPERTIES))
      throw new Unsupported(`prop ${name}`)
    // tamagui computes one transform, or one box shadow, from several of these
    if (config.transformProps.has(prop) || /^shadow[A-Z]/.test(prop))
      throw new Unsupported(`prop ${name}`)
    const expression = attributeExpression(attribute)
    if (prop === 'flex' && literalValue(expression) === 1) {
      for (const [property] of expandFlex(1, config.styleCompat)) fixed.delete(property)
      fill = true
      continue
    }
    const variants =
      prop === 'fontVariant' && expression?.type === 'ArrayExpression'
        ? children(expression, 'elements').map(literalValue)
        : undefined
    const value =
      variants &&
      variants.length > 0 &&
      variants.every((part) => typeof part === 'string')
        ? variants.join(' ')
        : literalValue(expression)
    if (value === undefined) {
      const computed = computedStyle(config, prop, expression, source, constants)
      if (!computed) throw new Unsupported(`expression ${name}`)
      for (const [property, css] of computed) {
        fixed.delete(property)
        inline.push(`${key(property)}: ${css}`)
      }
      continue
    }
    for (const [property, css] of fixedEntries(config, prop, value)) {
      fixed.delete(property)
      fixed.set(property, css)
    }
  }
  if (tail && !singleLine) throw new Unsupported('ellipsizeMode without numberOfLines')
  // an accessibility element is what a role already makes of a dom element
  if (accessible && !emitted.has('role')) throw new Unsupported('prop accessible')
  for (const entry of inline) {
    const property = entry.slice(0, entry.indexOf(':'))
    // an inline value would hide the same property's state values
    if (typeof fixed.get(property) === 'object')
      throw new Unsupported(`computed and state values on ${property}`)
    // tamagui's fixStyles: a border with a width is solid unless it says otherwise
    if (/^border.*Width$/.test(property)) {
      const line = property.replace(/Width$/, 'Style')
      if (!fixed.has(line)) fixed.set(line, 'solid')
    }
  }
  for (const property of [...fixed.keys()]) {
    if (!/^border.*Width$/.test(property)) continue
    const line = property.replace(/Width$/, 'Style')
    if (!fixed.has(line)) fixed.set(line, 'solid')
  }
  let base = element.piece
  if (element.sized) {
    // tamagui's getFontSized: size true is the font's sm step, else its 4
    size ??= 'sm' in (config.font.scales.size ?? {}) ? 'sm' : '4'
    if (!(size in (config.font.scales.size ?? {}))) throw new Unsupported(`size ${size}`)
    base += /^\d+$/.test(size) ? `[${size}]` : `[${quote(size)}]`
  }
  if (styleSpread) inline.push(`...${styleSpread}`)
  const pieces = [base]
  if (fill) pieces.push(FILL)
  if (singleLine) pieces.push('singleLine')
  return {
    attributes,
    pieces,
    fixed,
    inline,
    label,
  }
}

function camel(text: string) {
  const words = text.split(/[^A-Za-z0-9]+/).filter(Boolean)
  return words
    .map((word, index) =>
      index === 0
        ? word[0].toLowerCase() + word.slice(1)
        : word[0].toUpperCase() + word.slice(1),
    )
    .join('')
}

export function transformTamaguiLayout(
  source: string,
  filename: string,
  config: LayoutConfig,
): LayoutResult {
  const program: unknown = parseSync(filename, source).program
  if (!isNode(program)) throw new Error(`cannot parse ${filename}`)
  const out = new SourceEdits(source)
  const skipped = new Map<string, number>()
  const locals = new Map<
    string,
    { element: Element; specifier: Node; declaration: Node }
  >()
  const body = children(program, 'body')
  const constants = new Set<string>()
  for (const statement of body) {
    const from = child(statement, 'source')
    if (statement.type === 'VariableDeclaration' && statement.kind === 'const') {
      for (const declarator of children(statement, 'declarations')) {
        const id = child(declarator, 'id')
        if (
          id?.type === 'Identifier' &&
          typeof id.name === 'string' &&
          isNumeric(child(declarator, 'init'), constants)
        )
          constants.add(id.name)
      }
    }
    if (statement.type !== 'ImportDeclaration' || typeof from?.value !== 'string')
      continue
    if (!TAMAGUI_SOURCES.has(from.value)) continue
    for (const specifier of children(statement, 'specifiers')) {
      const imported = child(specifier, 'imported')
      const local = child(specifier, 'local')
      const importedName = typeof imported?.name === 'string' ? imported.name : undefined
      const element = importedName ? ELEMENTS[importedName] : undefined
      if (
        specifier.type === 'ImportSpecifier' &&
        element &&
        typeof local?.name === 'string'
      ) {
        locals.set(local.name, { element, specifier, declaration: statement })
      }
    }
  }
  let converted = 0
  const kept = new Set<string>()
  // each distinct piece once, by its source, under a name free in this file
  const declared = new Map<string, string>()
  const names = new Set<string>()
  const bases = new Map<string, string>()
  const taken = (name: string) =>
    names.has(name) || new RegExp(`(?<![\\w$])${name}(?![\\w$])`).test(source)
  const freeName = (stem: string) => {
    let name = stem
    for (let n = 2; taken(name); n++) name = `${stem}${n}`
    names.add(name)
    return name
  }
  const pieceFor = (result: Converted, element: Element, scope: string) => {
    const parts = result.pieces.map((piece) => {
      const base = piece.replace(/\[.*$/, '')
      const local = bases.get(base) ?? freeName(base)
      bases.set(base, local)
      return `${local}${piece.slice(base.length)}`
    })
    if (result.fixed.size === 0 && parts.length === 1) return parts[0]
    if (result.fixed.size > 0)
      parts.push(
        objectSource(collapseBox(collapseBox(result.fixed, 'padding'), 'margin')),
      )
    const expression = `style(${parts.join(', ')})`
    const known = declared.get(expression)
    if (known) return known
    const stem =
      (result.label && camel(result.label)) ||
      scope[0].toLowerCase() + scope.slice(1) + element.noun
    const name = freeName(stem)
    declared.set(expression, name)
    return name
  }
  const visit = (node: Node, scope: string, referencesOnly = false) => {
    if (node.type === 'FunctionDeclaration' || node.type === 'VariableDeclarator') {
      const id = child(node, 'id')
      if (id?.type === 'Identifier' && typeof id.name === 'string') scope = id.name
    }
    if (node.type === 'JSXElement' && !referencesOnly) {
      const opening = child(node, 'openingElement')
      const nameNode = opening && child(opening, 'name')
      const name =
        nameNode?.type === 'JSXIdentifier' && typeof nameNode.name === 'string'
          ? nameNode.name
          : undefined
      const local = name ? locals.get(name) : undefined
      if (opening && nameNode && local) {
        for (const attribute of children(opening, 'attributes')) {
          const value = child(attribute, 'value') ?? child(attribute, 'argument')
          if (value) visit(value, scope, true)
        }
        try {
          const result = convertElement(config, source, local.element, opening, constants)
          const attributes = [
            `{...${pieceFor(result, local.element, scope)}}`,
            ...result.attributes,
          ]
          if (result.inline.length)
            attributes.push(`style={{ ${result.inline.join(', ')} }}`)
          const closing = child(node, 'closingElement')
          const end = opening.selfClosing === true ? '/>' : '>'
          const indent = /[ \t]*$/.exec(source.slice(0, opening.start))?.[0] ?? ''
          const flat = `<${local.element.tag} ${attributes.join(' ')}${end === '>' ? '' : ' '}${end}`
          out.overwrite(
            opening.start,
            opening.end,
            indent.length + flat.length <= 100
              ? flat
              : `<${local.element.tag}\n${attributes.map((attribute) => `${indent}  ${attribute}\n`).join('')}${indent}${end}`,
          )
          const closingName = closing && child(closing, 'name')
          if (closingName)
            out.overwrite(closingName.start, closingName.end, local.element.tag)
          converted++
        } catch (error) {
          if (!(error instanceof Unsupported)) throw error
          skipped.set(error.message, (skipped.get(error.message) ?? 0) + 1)
          kept.add(name!)
        }
        for (const nested of children(node, 'children')) visit(nested, scope)
        return
      }
    }
    if (
      (node.type === 'Identifier' || node.type === 'JSXIdentifier') &&
      typeof node.name === 'string'
    ) {
      if (locals.has(node.name)) kept.add(node.name)
    }
    for (const value of Object.values(node)) {
      if (Array.isArray(value))
        for (const nested of value.filter(isNode)) visit(nested, scope, referencesOnly)
      else if (isNode(value)) visit(value, scope, referencesOnly)
    }
  }
  for (const statement of body)
    if (statement.type !== 'ImportDeclaration') visit(statement, 'piece')
  const removed = removeUnusedImports(source, locals, kept, out)
  if (converted > 0) {
    const last = body.findLast((statement) => statement.type === 'ImportDeclaration')
    const after = last?.end ?? 0
    const baseImports = [...bases.entries()]
      .sort(([a], [b]) => a.localeCompare(b))
      .map(([base, local]) => (base === local ? base : `${base} as ${local}`))
    const lines = [`import { ${baseImports.join(', ')} } from '${config.baseModule}'`]
    if (declared.size > 0) {
      const one = body.find(
        (statement) =>
          statement.type === 'ImportDeclaration' &&
          statement.importKind !== 'type' &&
          child(statement, 'source')?.value === 'one',
      )
      const named = one
        ? children(one, 'specifiers').filter(
            (specifier) => specifier.type === 'ImportSpecifier',
          )
        : []
      const tail = named.at(-1)
      const styleImport = named.find(
        (specifier) =>
          specifier.importKind !== 'type' &&
          child(specifier, 'imported')?.name === 'style',
      )
      const styleLocal = styleImport && child(styleImport, 'local')?.name
      const styleName = typeof styleLocal === 'string' ? styleLocal : freeName('style')
      if (!styleImport) {
        const binding = styleName === 'style' ? 'style' : `style as ${styleName}`
        if (tail) out.appendRight(tail.end, `, ${binding}`)
        else lines.unshift(`import { ${binding} } from 'one'`)
      }
      lines.push('')
      for (const [expression, name] of declared)
        lines.push(`const ${name} = ${styleName}${expression.slice('style'.length)}`, '')
      lines.pop()
    }
    // a removed import took its line end with it
    const text = lines.join('\n')
    out.appendLeft(after, last && removed.has(last) ? `${text}\n` : `\n${text}`)
  }
  return { code: out.toString(), converted, skipped }
}

// drops the import of each element no longer named, and a declaration left empty
function removeUnusedImports(
  source: string,
  locals: Map<string, { specifier: Node; declaration: Node }>,
  kept: Set<string>,
  out: SourceEdits,
) {
  const unused = new Map<Node, Set<Node>>()
  const removed = new Set<Node>()
  for (const [name, { specifier, declaration }] of locals) {
    if (kept.has(name)) continue
    unused.set(declaration, (unused.get(declaration) ?? new Set()).add(specifier))
  }
  for (const [declaration, gone] of unused) {
    const all = children(declaration, 'specifiers')
    if (gone.size === all.length) {
      const end = source[declaration.end] === '\n' ? declaration.end + 1 : declaration.end
      out.remove(declaration.start, end)
      removed.add(declaration)
      continue
    }
    const named = all.filter((specifier) => specifier.type === 'ImportSpecifier')
    const first = named[0]
    const last = named.at(-1)
    if (!first || !last) continue
    const remaining = named.filter((specifier) => !gone.has(specifier))
    out.overwrite(
      first.start,
      last.end,
      remaining
        .map((specifier) => source.slice(specifier.start, specifier.end))
        .join(', '),
    )
  }
  return removed
}
