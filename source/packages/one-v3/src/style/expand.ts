// expands every css shorthand into its longhands, so each atomic class sets one
// property and `padding` then `paddingTop` are two writes to `paddingTop`.
// tamagui expands the same set at the same step (`helpers/expandStyle.ts`),
// keeping block-axis logicals physical and inline-axis logicals logical.

export type Scalar = string | number

const hitSlop = '--one-hit-slop'
export const hitSlopSides = [
  '--one-hit-slop-top',
  '--one-hit-slop-right',
  '--one-hit-slop-bottom',
  '--one-hit-slop-left',
] as const

export function isHitSlopSide(property: string) {
  return hitSlopSides.some((side) => side === property)
}

// splits on whitespace outside parens and quotes, so `rgb(1, 2, 3)` and
// `calc(1px + 1px)` stay one component (tamagui `helpers/borderComponents.ts`)
export function splitComponents(value: string): string[] {
  return splitTopLevel(value)
}

function splitTopLevel(value: string, separator?: ',' | '/'): string[] {
  const out: string[] = []
  let depth = 0
  let start = 0
  let quote: '"' | "'" | undefined
  for (let index = 0; index < value.length; index++) {
    const char = value[index]
    if (char === '\\') index++
    else if (quote) {
      if (char === quote) quote = undefined
    } else if (char === '"' || char === "'") quote = char
    else if (char === '(') depth++
    else if (char === ')') depth--
    else if (depth === 0 && (separator ? char === separator : /\s/.test(char))) {
      const part = value.slice(start, index).trim()
      if (part || separator) out.push(part)
      start = index + 1
    }
  }
  const part = value.slice(start).trim()
  if (part || separator) out.push(part)
  return out
}

const wideKeywords = new Set(['inherit', 'initial', 'unset', 'revert', 'revert-layer'])

const sides = ['Top', 'Right', 'Bottom', 'Left'] as const
const corners = ['TopLeft', 'TopRight', 'BottomRight', 'BottomLeft'] as const

// css box order: one value for all, then top/bottom right/left, then top
// right/left bottom, then all four
function box(value: Scalar): Scalar[] | undefined {
  if (typeof value === 'number') return [value, value, value, value]
  const parts = splitComponents(value)
  if (parts.length === 1) return [value, value, value, value]
  if (parts.length === 2) return [parts[0], parts[1], parts[0], parts[1]]
  if (parts.length === 3) return [parts[0], parts[1], parts[2], parts[1]]
  if (parts.length === 4) return parts
}

function pair(value: Scalar): Scalar[] | undefined {
  if (typeof value === 'number') return [value, value]
  const parts = splitComponents(value)
  if (parts.length === 1) return [value, value]
  if (parts.length === 2) return parts
}

const lineStyles = new Set([
  'none',
  'hidden',
  'dotted',
  'dashed',
  'solid',
  'double',
  'groove',
  'ridge',
  'inset',
  'outset',
])
const colorFunction =
  /^(?:rgba?|hsla?|hwb|lab|lch|oklab|oklch|color|color-mix|light-dark)\(/i
const lengthLike = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:%|[a-z]+)?$/i

// a missing component resets to its initial value, as the shorthand does
function borderParts(
  value: Scalar,
  allowAuto: boolean,
): [Scalar, string, string] | undefined {
  if (typeof value === 'number') return [value, 'none', 'currentcolor']
  const found: { width?: Scalar; style?: string; color?: string } = {}
  const unknown: string[] = []
  for (const part of splitComponents(value)) {
    if (part.startsWith('var(')) unknown.push(part)
    else if (lineStyles.has(part) || (allowAuto && part === 'auto')) found.style = part
    else if (colorFunction.test(part)) found.color = part
    else if (
      part === 'thin' ||
      part === 'medium' ||
      part === 'thick' ||
      lengthLike.test(part) ||
      /^-?[a-z][a-z0-9-]*\(/i.test(part)
    ) {
      found.width = part
    } else found.color = part
  }
  // a var() is only known when it fills the one component left: `1px solid var(--line)`
  if (unknown.length) {
    const keys: ('width' | 'style' | 'color')[] = ['width', 'style', 'color']
    const missing = keys.filter((key) => found[key] === undefined)
    if (unknown.length > 1 || missing.length !== 1) return
    found[missing[0]] = unknown[0]
  }
  return [found.width ?? 'medium', found.style ?? 'none', found.color ?? 'currentcolor']
}

// css `flex`: a lone number is `<n> 1 0%`, `none` is `0 0 auto`, `auto` is `1 1 auto`
function flex(value: Scalar): Scalar[] | undefined {
  if (typeof value === 'number') return [value, 1, '0%']
  if (value === 'none') return [0, 0, 'auto']
  if (value === 'auto') return [1, 1, 'auto']
  const parts = splitComponents(value)
  const numeric = (part: string) => /^[+-]?(?:\d+\.?\d*|\.\d+)$/.test(part)
  if (parts.some((part) => part.startsWith('var('))) return
  if (parts.length === 1)
    return numeric(parts[0]) ? [parts[0], 1, '0%'] : [1, 1, parts[0]]
  if (parts.length === 2) {
    return numeric(parts[1]) ? [parts[0], parts[1], '0%'] : [parts[0], 1, parts[1]]
  }
  if (parts.length === 3) return parts
}

const timeLike = /^[+-]?(?:\d+\.?\d*|\.\d+)m?s$/i
const easingLike =
  /^(?:(?:ease|ease-in|ease-out|ease-in-out|linear|step-start|step-end)|(?:cubic-bezier|steps|linear)\([\s\S]*\))$/i

// each longhand takes a comma list with one entry per transition
function transition(value: Scalar): Record<string, string> | undefined {
  if (typeof value === 'number') return
  const property: string[] = []
  const duration: string[] = []
  const timing: string[] = []
  const delay: string[] = []
  const behavior: string[] = []
  for (const item of splitTopLevel(value, ',')) {
    let name = 'all'
    let time: string | undefined
    let wait = '0s'
    let ease = 'ease'
    let mode = 'normal'
    for (const part of splitComponents(item)) {
      if (part.startsWith('var(')) return
      if (timeLike.test(part)) {
        if (time === undefined) time = part
        else wait = part
      } else if (easingLike.test(part)) ease = part
      else if (part === 'allow-discrete' || part === 'normal') mode = part
      else name = part
    }
    property.push(name)
    duration.push(time ?? '0s')
    timing.push(ease)
    delay.push(wait)
    behavior.push(mode)
  }
  return {
    transitionProperty: property.join(', '),
    transitionDuration: duration.join(', '),
    transitionTimingFunction: timing.join(', '),
    transitionDelay: delay.join(', '),
    transitionBehavior: behavior.join(', '),
  }
}

function each(
  prefix: string,
  names: readonly string[],
  suffix: string,
  values: Scalar[],
) {
  const out: Record<string, Scalar> = {}
  names.forEach((name, index) => {
    out[`${prefix}${name}${suffix}`] = values[index]
  })
  return out
}

function borderSide(side: string, value: Scalar): Record<string, Scalar> | undefined {
  const parts = borderParts(value, false)
  if (!parts) return
  return {
    [`border${side}Width`]: parts[0],
    [`border${side}Style`]: parts[1],
    [`border${side}Color`]: parts[2],
  }
}

function onPair(first: string, second: string) {
  return (value: Scalar) => {
    const values = pair(value)
    return values && { [first]: values[0], [second]: values[1] }
  }
}

function onBox(prefix: string, suffix = '') {
  return (value: Scalar) => {
    const values = box(value)
    return values && each(prefix, sides, suffix, values)
  }
}

function onSlash(first: string, second: string) {
  return (value: Scalar) => {
    if (typeof value === 'number') return { [first]: value, [second]: 'auto' }
    const [start, end] = splitTopLevel(value, '/')
    return {
      [first]: start,
      [second]: end ?? (start.startsWith('span') ? 'auto' : start),
    }
  }
}

const imageFunction =
  /^(?:url|src|image|(?:-webkit-)?image-set|cross-fade|element|paint|(?:repeating-)?(?:linear|radial|conic)-gradient)\(/i

function background(value: Scalar): Record<string, Scalar> | undefined {
  if (typeof value === 'number') return
  // layered images stay one backgroundImage list, which every renderer paints in order
  const layers = splitTopLevel(value, ',')
  if (
    layers.length > 1
      ? !layers.every(
          (layer) => splitComponents(layer).length === 1 && imageFunction.test(layer),
        )
      : splitComponents(value).length > 1
  )
    return
  if (value === 'none' || imageFunction.test(value)) {
    return { backgroundImage: value, backgroundColor: 'transparent' }
  }
  return { backgroundImage: 'none', backgroundColor: value }
}

type Expander = (value: Scalar) => Record<string, Scalar> | undefined

// the longhands a css-wide keyword reaches, and the splitter for any other value;
// a shorthand missing here passes through only if it is no shorthand at all
const shorthands: Record<string, [longhands: string[], split: Expander | undefined]> = {}

function define(name: string, longhands: string[], split?: Expander) {
  shorthands[name] = [longhands, split]
}

for (const space of ['padding', 'margin', 'scrollPadding', 'scrollMargin']) {
  define(
    space,
    sides.map((side) => `${space}${side}`),
    onBox(space),
  )
  define(
    `${space}Block`,
    [`${space}Top`, `${space}Bottom`],
    onPair(`${space}Top`, `${space}Bottom`),
  )
  define(
    `${space}Inline`,
    [`${space}InlineStart`, `${space}InlineEnd`],
    onPair(`${space}InlineStart`, `${space}InlineEnd`),
  )
  define(`${space}BlockStart`, [`${space}Top`], (value) => ({ [`${space}Top`]: value }))
  define(`${space}BlockEnd`, [`${space}Bottom`], (value) => ({
    [`${space}Bottom`]: value,
  }))
}
define('inset', ['top', 'right', 'bottom', 'left'], (value) => {
  const values = box(value)
  return (
    values && { top: values[0], right: values[1], bottom: values[2], left: values[3] }
  )
})
define('insetBlock', ['top', 'bottom'], onPair('top', 'bottom'))
define('insetBlockStart', ['top'], (value) => ({ top: value }))
define('insetBlockEnd', ['bottom'], (value) => ({ bottom: value }))
define('insetInline', ['insetInlineStart', 'insetInlineEnd'], onPair(
  'insetInlineStart',
  'insetInlineEnd',
))
define('gap', ['rowGap', 'columnGap'], onPair('rowGap', 'columnGap'))
define('overflow', ['overflowX', 'overflowY'], onPair('overflowX', 'overflowY'))
define('overscrollBehavior', ['overscrollBehaviorX', 'overscrollBehaviorY'], onPair(
  'overscrollBehaviorX',
  'overscrollBehaviorY',
))
define('placeItems', ['alignItems', 'justifyItems'], onPair('alignItems', 'justifyItems'))
define('placeContent', ['alignContent', 'justifyContent'], onPair(
  'alignContent',
  'justifyContent',
))
define('placeSelf', ['alignSelf', 'justifySelf'], onPair('alignSelf', 'justifySelf'))
define('flex', ['flexGrow', 'flexShrink', 'flexBasis'], (value) => {
  const values = flex(value)
  return values && { flexGrow: values[0], flexShrink: values[1], flexBasis: values[2] }
})
define('flexFlow', ['flexDirection', 'flexWrap'], (value) => {
  if (typeof value === 'number') return
  const out: Record<string, Scalar> = { flexDirection: 'row', flexWrap: 'nowrap' }
  for (const part of splitComponents(value)) {
    if (part.startsWith('var(')) return
    out[part.includes('wrap') ? 'flexWrap' : 'flexDirection'] = part
  }
  return out
})
define('gridRow', ['gridRowStart', 'gridRowEnd'], onSlash('gridRowStart', 'gridRowEnd'))
define('gridColumn', ['gridColumnStart', 'gridColumnEnd'], onSlash(
  'gridColumnStart',
  'gridColumnEnd',
))
define(
  'borderRadius',
  corners.map((corner) => `border${corner}Radius`),
  (value) => {
    if (typeof value === 'number')
      return each('border', corners, 'Radius', box(value) ?? [])
    const [horizontal, vertical] = splitTopLevel(value, '/')
    const across = box(horizontal)
    const down = vertical === undefined ? across : box(vertical)
    if (!across || !down) return
    return each(
      'border',
      corners,
      'Radius',
      across.map((value, index) =>
        value === down[index] ? value : `${value} ${down[index]}`,
      ),
    )
  },
)
for (const part of ['Width', 'Style', 'Color']) {
  define(
    `border${part}`,
    sides.map((side) => `border${side}${part}`),
    onBox('border', part),
  )
  define(
    `borderBlock${part}`,
    [`borderTop${part}`, `borderBottom${part}`],
    onPair(`borderTop${part}`, `borderBottom${part}`),
  )
  define(
    `borderInline${part}`,
    [`borderInlineStart${part}`, `borderInlineEnd${part}`],
    onPair(`borderInlineStart${part}`, `borderInlineEnd${part}`),
  )
}
const sideParts = (side: string) =>
  ['Width', 'Style', 'Color'].map((part) => `border${side}${part}`)
define('border', sides.flatMap(sideParts), (value) => {
  const out: Record<string, Scalar> = {}
  for (const side of sides) {
    const parts = borderSide(side, value)
    if (!parts) return
    Object.assign(out, parts)
  }
  return out
})
for (const side of [...sides, 'InlineStart', 'InlineEnd']) {
  define(`border${side}`, sideParts(side), (value) => borderSide(side, value))
}
define('borderBlock', [...sideParts('Top'), ...sideParts('Bottom')], (value) => {
  const top = borderSide('Top', value)
  const bottom = borderSide('Bottom', value)
  return top && bottom && { ...top, ...bottom }
})
define('borderInline', [...sideParts('InlineStart'), ...sideParts('InlineEnd')], (
  value,
) => {
  const start = borderSide('InlineStart', value)
  const end = borderSide('InlineEnd', value)
  return start && end && { ...start, ...end }
})
define('outline', ['outlineWidth', 'outlineStyle', 'outlineColor'], (value) => {
  const parts = borderParts(value, true)
  return (
    parts && { outlineWidth: parts[0], outlineStyle: parts[1], outlineColor: parts[2] }
  )
})
define('transition', [
  'transitionProperty',
  'transitionDuration',
  'transitionTimingFunction',
  'transitionDelay',
  'transitionBehavior',
], transition)
define('background', [
  'backgroundImage',
  'backgroundPositionX',
  'backgroundPositionY',
  'backgroundSize',
  'backgroundRepeat',
  'backgroundAttachment',
  'backgroundOrigin',
  'backgroundClip',
  'backgroundColor',
], background)
define('textDecoration', [
  'textDecorationLine',
  'textDecorationStyle',
  'textDecorationColor',
], (value) =>
  typeof value === 'string' && /^(?:none|underline|overline|line-through)$/.test(value)
    ? { textDecorationLine: value }
    : undefined)
const fontStretches = new Set([
  'ultra-condensed',
  'extra-condensed',
  'condensed',
  'semi-condensed',
  'semi-expanded',
  'expanded',
  'extra-expanded',
  'ultra-expanded',
])
const fontSize =
  /^(?:xx-small|x-small|small|medium|large|x-large|xx-large|xxx-large|larger|smaller|math|(?:calc|clamp|min|max)\(.*\))$/

// [style || caps || weight || stretch] size[/line-height] family. a system font
// keyword or a var() standing for several parts cannot be split. the font
// variant and feature subproperties the shorthand also resets are left alone
function font(value: Scalar): Record<string, Scalar> | undefined {
  if (typeof value === 'number' || value.includes('var(')) return
  const parts = splitComponents(value)
  // a variable font takes any weight from 1 to 1000. a bare number with no size after
  // it is read as the size
  return (
    fontParts(parts, /^(?:bold|bolder|lighter|[1-9]\d{0,2}(?:\.\d+)?|1000)$/) ??
    fontParts(parts, /^(?:bold|bolder|lighter|[1-9]00)$/)
  )
}
function fontParts(
  parts: string[],
  fontWeight: RegExp,
): Record<string, Scalar> | undefined {
  const out: Record<string, Scalar> = {
    fontStyle: 'normal',
    fontVariantCaps: 'normal',
    fontWeight: 'normal',
    fontStretch: 'normal',
  }
  let index = 0
  for (; index < parts.length; index++) {
    const part = parts[index]
    if (part === 'italic' || part === 'oblique') out.fontStyle = part
    else if (part === 'small-caps') out.fontVariantCaps = part
    else if (fontWeight.test(part)) out.fontWeight = part
    else if (fontStretches.has(part)) out.fontStretch = part
    else if (part !== 'normal') break
  }
  const first = parts[index]
  if (!first) return
  const slash = splitTopLevel(first, '/')
  if (slash.length > 2) return
  const size = slash[0]
  if (!size || !(lengthLike.test(size) || fontSize.test(size))) return
  let line: string | undefined
  let next = index + 1
  if (slash.length === 2) {
    if (slash[1]) line = slash[1]
    else if (next < parts.length) line = parts[next++]
    else return
  } else if (next < parts.length && parts[next].startsWith('/')) {
    const tail = parts[next++].slice(1)
    if (tail) {
      if (splitTopLevel(tail, '/').length > 1) return
      line = tail
    } else if (next < parts.length) line = parts[next++]
    else return
  }
  const family = parts.slice(next).join(' ')
  if (!family) return
  out.fontSize = size
  out.lineHeight = line ?? 'normal'
  out.fontFamily = family
  return out
}
define('font', [
  'fontStyle',
  'fontVariantCaps',
  'fontWeight',
  'fontStretch',
  'fontSize',
  'lineHeight',
  'fontFamily',
], font)
// omitting the trim keyword means trim-both, omitting the edge means auto
define('textBox', ['textBoxTrim', 'textBoxEdge'], (value) => {
  if (value === 'normal') return { textBoxTrim: 'none', textBoxEdge: 'auto' }
  if (typeof value === 'number') return
  const parts = splitComponents(value)
  const trim = /^(?:none|trim-start|trim-end|trim-both)$/
  const edge = parts.filter((part) => !trim.test(part))
  if (parts.length - edge.length > 1) return
  return {
    textBoxTrim: parts.find((part) => trim.test(part)) ?? 'trim-both',
    textBoxEdge: edge.join(' ') || 'auto',
  }
})
define('listStyle', ['listStyleType', 'listStylePosition', 'listStyleImage'], (value) => {
  if (typeof value === 'number') return
  const parts = splitComponents(value)
  if (parts.length === 0 || parts.length > 3) return
  let type: string | undefined
  let position: string | undefined
  let image: string | undefined
  let none = 0
  for (const part of parts) {
    const keyword = part.toLowerCase()
    if (keyword === 'none') {
      none++
    } else if (keyword === 'inside' || keyword === 'outside') {
      if (position) return
      position = keyword
    } else if (imageFunction.test(part)) {
      if (image) return
      image = part
    } else {
      if (type || wideKeywords.has(keyword) || /^(?:var|env)\(/i.test(part)) return
      type = part
    }
  }
  // css-lists assigns none to each of type and image left unspecified.
  if (none > 2 - Number(Boolean(type)) - Number(Boolean(image))) return
  return {
    listStyleType: type ?? (none ? 'none' : 'disc'),
    listStylePosition: position ?? 'outside',
    listStyleImage: image ?? 'none',
  }
})
const animationSlots: [property: string, initial: string, matches: RegExp][] = [
  ['animationDuration', '0s', timeLike],
  ['animationDelay', '0s', timeLike],
  ['animationTimingFunction', 'ease', easingLike],
  [
    'animationIterationCount',
    '1',
    /^(?:infinite|[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)$/i,
  ],
  ['animationDirection', 'normal', /^(?:normal|reverse|alternate|alternate-reverse)$/i],
  ['animationFillMode', 'none', /^(?:none|forwards|backwards|both)$/i],
  ['animationPlayState', 'running', /^(?:running|paused)$/i],
  [
    'animationName',
    'none',
    /^(?:"(?:[^"\\\r\n\f]|\\[\s\S])*"|'(?:[^'\\\r\n\f]|\\[\s\S])*'|(?:--|-?(?:[a-z_\u0080-\uffff]|\\[^\r\n\f]))(?:[\w\u0080-\uffff-]|\\[^\r\n\f])*)$/i,
  ],
]

// the first time is duration, and unclaimed keywords take precedence over the
// keyframes name (css animations §3.10).
define(
  'animation',
  animationSlots.map(([property]) => property),
  (value) => {
    if (typeof value === 'number') return
    const animations: Record<string, string>[] = []
    for (const item of splitTopLevel(value, ',')) {
      const words = splitComponents(item)
      if (words.length === 0) return
      const parts: Record<string, string> = {}
      for (const word of words) {
        if (wideKeywords.has(word.toLowerCase())) return
        const slot = animationSlots.find(
          ([property, , matches]) => parts[property] === undefined && matches.test(word),
        )
        if (!slot) return
        const [property] = slot
        if (
          (property === 'animationDuration' || property === 'animationIterationCount') &&
          Number.parseFloat(word) < 0
        )
          return
        parts[property] = word
      }
      animations.push(parts)
    }
    return Object.fromEntries(
      animationSlots.map(([property, initial]) => [
        property,
        animations.map((parts) => parts[property] ?? initial).join(', '),
      ]),
    )
  },
)

// only the css-wide keywords split; write other values as longhands
for (const [name, longhands] of Object.entries({
  columns: ['columnWidth', 'columnCount'],
  grid: [
    'gridTemplateRows',
    'gridTemplateColumns',
    'gridTemplateAreas',
    'gridAutoRows',
    'gridAutoColumns',
    'gridAutoFlow',
  ],
  gridTemplate: ['gridTemplateRows', 'gridTemplateColumns', 'gridTemplateAreas'],
  gridArea: ['gridRowStart', 'gridColumnStart', 'gridRowEnd', 'gridColumnEnd'],
  mask: [
    'maskImage',
    'maskPosition',
    'maskSize',
    'maskRepeat',
    'maskOrigin',
    'maskClip',
    'maskComposite',
    'maskMode',
  ],
  borderImage: [
    'borderImageSource',
    'borderImageSlice',
    'borderImageWidth',
    'borderImageOutset',
    'borderImageRepeat',
  ],
})) {
  define(name, longhands)
}

// expands one authored property into longhands, recursing so `border` reaches
// `borderTopWidth`; undefined means the value cannot be split where it is written
export function expandProperty(
  property: string,
  value: Scalar,
): Record<string, Scalar> | undefined {
  if (property === hitSlop || isHitSlopSide(property)) {
    const values = property === hitSlop ? box(value) : [value]
    if (!values || !values.every(validHitSlopLength)) return
    const keys = property === hitSlop ? hitSlopSides : [property]
    return Object.fromEntries(
      keys.map((key, index) => {
        const length = values[index]!
        return [key, typeof length === 'number' ? `${length}px` : length]
      }),
    )
  }
  const shorthand = shorthands[property]
  if (!shorthand) return { [property]: value }
  const [longhands, split] = shorthand
  if (typeof value === 'string' && wideKeywords.has(value)) {
    return Object.fromEntries(longhands.map((longhand) => [longhand, value]))
  }
  const parts = split?.(value)
  if (!parts) return
  const out: Record<string, Scalar> = {}
  for (const [longhand, part] of Object.entries(parts)) {
    const expanded = expandProperty(longhand, part)
    if (!expanded) return
    Object.assign(out, expanded)
  }
  return out
}

function validHitSlopLength(value: Scalar) {
  if (typeof value === 'number') return Number.isFinite(value) && value >= 0
  return (
    wideKeywords.has(value) ||
    value === '0' ||
    /^(?:\+?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?(?:px|cm|mm|q|in|pc|pt|em|rem|ex|rex|cap|rcap|ch|rch|ic|ric|lh|rlh|(?:s|l|d)?v(?:w|h|i|b|min|max)|cq(?:w|h|i|b|min|max))|(?:var|calc|min|max|clamp)\(.+\))$/i.test(
      value,
    )
  )
}
