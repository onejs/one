import { expandProperty, splitComponents, type Scalar } from './expand'
import type { ExtractedSlot, StyleDeclaration } from './types'

const states: Record<string, [rank: number, selector: string]> = {
  hover: [0, ':hover'],
  'focus-within': [1, ':focus-within'],
  focus: [2, ':focus'],
  'focus-visible': [3, ':focus-visible'],
  active: [4, ':active'],
  disabled: [5, ':disabled, [data-disabled]'],
}

type Condition = {
  key: string
  applies: boolean
  bucket: number
  selector: string
  wrappers: string[]
}

// react's unitless list (`react-dom` CSSProperty isUnitlessNumber); others get px
const unitless = new Set([
  'animationIterationCount',
  'aspectRatio',
  'borderImageOutset',
  'borderImageSlice',
  'borderImageWidth',
  'columnCount',
  'columns',
  'fillOpacity',
  'flex',
  'flexGrow',
  'flexShrink',
  'floodOpacity',
  'fontWeight',
  'gridColumnEnd',
  'gridColumnStart',
  'gridRowEnd',
  'gridRowStart',
  'lineClamp',
  'lineHeight',
  'opacity',
  'order',
  'orphans',
  'scale',
  'stopOpacity',
  'strokeDasharray',
  'strokeDashoffset',
  'strokeMiterlimit',
  'strokeOpacity',
  'strokeWidth',
  'tabSize',
  'widows',
  'zIndex',
  'zoom',
  'WebkitLineClamp',
])

function cssValue(property: string, value: Scalar) {
  if (typeof value === 'string' || property.startsWith('--') || unitless.has(property)) {
    return String(value)
  }
  return `${value}px`
}

// safari still reads only the prefixed spelling of these
const webkitPrefixed = new Set(['userSelect'])

function cssName(property: string) {
  if (property.startsWith('--')) return property
  const name = property.replace(/[A-Z]/g, (letter) => `-${letter.toLowerCase()}`)
  return name.startsWith('webkit-') || name.startsWith('moz-') || name.startsWith('ms-')
    ? `-${name}`
    : name
}

// cyrb53 as eight lowercase base-36 digits: short names, safe where class
// matching ignores case, with room for every class an app defines
function hash(text: string) {
  let h1 = 0xdeadbeef
  let h2 = 0x41c6ce57
  for (let index = 0; index < text.length; index++) {
    const code = text.charCodeAt(index)
    h1 = Math.imul(h1 ^ code, 2654435761)
    h2 = Math.imul(h2 ^ code, 1597334677)
  }
  h1 = Math.imul(h1 ^ (h1 >>> 16), 2246822507) ^ Math.imul(h2 ^ (h2 >>> 13), 3266489909)
  h2 = Math.imul(h2 ^ (h2 >>> 16), 2246822507) ^ Math.imul(h1 ^ (h1 >>> 13), 3266489909)
  const value = 4294967296 * (2097151 & h2) + (h1 >>> 0)
  return value.toString(36).padStart(8, '0').slice(-8)
}

function isConditional(
  value: unknown,
): value is Record<string, Scalar | null | undefined> {
  return typeof value === 'object' && value !== null
}

// the string spelling of the same object: '12px 16px md:24px hover:dark:red'.
// a token led by conditions starts that condition's value and later plain
// tokens continue it. css has no bare `name:` token outside quotes and parens,
// so every such token is a condition and an unknown one throws
export function conditionalString(value: string) {
  const out: Record<string, string> = {}
  let current = 'default'
  let conditional = false
  for (const token of splitComponents(value)) {
    const match = /^((?:[a-z][a-z0-9-]*:)+)(.+)$/.exec(token)
    if (match) {
      current = match[1].slice(0, -1)
      out[current] = match[2]
      conditional = true
    } else out[current] = out[current] === undefined ? token : `${out[current]} ${token}`
  }
  return conditional ? out : undefined
}

export function createAtomicStyles(
  platformName: string | undefined,
  queries: Record<string, string> = {},
) {
  let media = Object.entries(queries)
  const conditions = new Map<string, Condition>()

  // precedence packs, most significant first: a platform condition, the number of
  // conditions, then up to three ranks high to low (media, then scheme, then state)
  function condition(text: string): Condition {
    const known = conditions.get(text)
    if (known) return known
    const atoms = text === 'default' ? [] : text.split(':')
    let platform = 0
    let applies = true
    const parts: [rank: number, atom: string, selector: string, wrapper: string][] = []
    for (const atom of atoms) {
      if (atom === 'web' || atom === 'ios' || atom === 'android') {
        platform = 1
        applies &&= atom === platformName
        continue
      }
      const state = states[atom]
      if (state) {
        parts.push([
          225 + state[0],
          atom,
          `:where(${state[1]})`,
          atom === 'hover' ? '@media (hover: hover)' : '',
        ])
        continue
      }
      // the value an element starts from when it first renders or leaves display: none
      if (atom === 'starting') {
        parts.push([255, atom, '', '@starting-style'])
        continue
      }
      if (atom === 'dark' || atom === 'light') {
        parts.push([129, atom, '', `@media (prefers-color-scheme: ${atom})`])
        continue
      }
      if (atom === 'reduced-motion') {
        parts.push([130, atom, '', '@media (prefers-reduced-motion: reduce)'])
        continue
      }
      const index = media.findIndex(([name]) => name === atom)
      if (index === -1)
        throw new Error(`style(): unknown condition "${atom}" in "${text}"`)
      if (index > 63) throw new Error('style(): at most 64 media queries')
      parts.push([1 + index, atom, '', `@media ${media[index][1]}`])
    }
    if (parts.length > 3)
      throw new Error(`style(): at most three conditions in "${text}"`)
    parts.sort((a, b) => b[0] - a[0])
    let bucket = platform * 4 + parts.length
    for (let index = 0; index < 3; index++)
      bucket = bucket * 256 + (parts[index]?.[0] ?? 0)
    const result: Condition = {
      key:
        [...(platform ? [platformName] : []), ...parts.map((part) => part[1])].join(
          ':',
        ) || 'default',
      applies,
      bucket,
      selector: parts.map((part) => part[2]).join(''),
      wrappers: parts.map((part) => part[3]).filter(Boolean),
    }
    conditions.set(text, result)
    return result
  }

  const atoms = new Map<string, StyleDeclaration>()
  const buckets = new Set<number>()

  function ruleFor(className: string, property: string, value: string, when: Condition) {
    const name = cssName(property)
    const declaration = webkitPrefixed.has(property)
      ? `-webkit-${name}:${value};${name}:${value}`
      : `${name}:${value}`
    let rule = `.${className}${when.selector}{${declaration}}`
    for (const wrapper of when.wrappers) rule = `${wrapper}{${rule}}`
    return { className, property, rule, bucket: when.bucket }
  }

  function atom(property: string, value: Scalar, when: Condition): StyleDeclaration {
    const css = cssValue(property, value)
    const className = `_${hash(`${property}|${when.key}|${css}`)}`
    const known = atoms.get(className)
    if (known) return known
    const created = { ...ruleFor(className, property, css, when), value: css }
    atoms.set(className, created)
    buckets.add(when.bucket)
    return created
  }

  function compile(
    properties: Readonly<Record<string, unknown>>,
    slots: {
      delete(slot: string): unknown
      set(slot: string, value: StyleDeclaration): unknown
    },
  ) {
    for (const [property, authored] of Object.entries(properties)) {
      const values = isConditional(authored)
        ? authored
        : (typeof authored === 'string' && conditionalString(authored)) || {
            default: authored,
          }
      for (const [text, value] of Object.entries(values)) {
        if (typeof value !== 'string' && typeof value !== 'number') continue
        const when = condition(text)
        if (!when.applies) continue
        const longhands = expandProperty(property, value)
        if (!longhands) {
          throw new Error(
            `style(): cannot split ${property}: ${value} into longhands; write them out`,
          )
        }
        for (const [longhand, part] of Object.entries(longhands)) {
          const slot = `${longhand}|${when.key}`
          slots.delete(slot)
          slots.set(slot, atom(longhand, part, when))
        }
      }
    }
  }

  return {
    buckets,
    compile,
    condition,
    materialize({ property, value, condition: name }: ExtractedSlot, className: string) {
      return ruleFor(className, property, value, condition(name))
    },
    configure(queries: Record<string, string>) {
      media = Object.entries(queries)
      conditions.clear()
    },
  }
}
