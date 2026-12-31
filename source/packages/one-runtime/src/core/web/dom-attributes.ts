// element attributes read from the React props an HTML host element carries,
// written as React DOM writes them (plans/one/one-v3/html-api-series-a.md rows 15, 24).
// the style attribute reads as React DOM sets each declaration; Chromium's
// serializer also folds complete shorthands and normalizes values.

import { ElementGeometry } from './dom-geometry'
import {
  DOMInlineStyle,
  inlineStyleText,
  reactInlineStyle,
  reactStyleProperty,
  type InlineStyle,
} from './dom-inline-style'
import { observing } from './dom-mutations'
import { DOMTokenList } from './dom-token-list'

type AttributeSource = { readonly tag: string; readonly props: object }

// props React DOM writes under another attribute name
const ATTRIBUTE_NAMES: Record<string, string> = {
  className: 'class',
  htmlFor: 'for',
  httpEquiv: 'http-equiv',
  acceptCharset: 'accept-charset',
  tabIndex: 'tabindex',
}
const PROP_NAMES = Object.fromEntries(
  Object.entries(ATTRIBUTE_NAMES).map(([prop, name]) => [name, prop]),
)

const SKIPPED = new Set([
  'children',
  'peachStylesheet',
  'dangerouslySetInnerHTML',
  'suppressContentEditableWarning',
  'suppressHydrationWarning',
  'defaultValue',
  'defaultChecked',
  'checked',
])

function attributeName(prop: string, tag: string) {
  if (prop === 'value' && (tag === 'input' || tag === 'textarea' || tag === 'select'))
    return
  if (SKIPPED.has(prop) || /^on[A-Z]/.test(prop)) return
  return ATTRIBUTE_NAMES[prop] ?? (/^(data|aria)-/.test(prop) ? prop : prop.toLowerCase())
}

// React DOM writes true as an empty boolean attribute and drops false, except
// data and aria attributes, which take the text of any primitive
function attributeValue(prop: string, value: unknown) {
  if (value === null || value === undefined) return null
  if (/^(data|aria)-/.test(prop))
    return typeof value === 'function' || typeof value === 'symbol' ? null : String(value)
  if (value === true) return ''
  if (value === false || typeof value === 'function' || typeof value === 'symbol')
    return null
  return String(value)
}

// attributes written through the element rather than by React, keyed by prop
// name, undefined for a removed one. as in a browser they outlive renders
// until React writes that prop again
const inlineWrites = new WeakMap<object, InlineStyle | null>()
const written = new WeakMap<object, Map<string, string | undefined>>()
let hasElementWrites = false

export function elementFacts<Props extends object>(
  element: object,
  props: Props,
): Props & { inlineStyle?: InlineStyle | null } {
  if (!hasElementWrites) return props
  const writes = written.get(element)
  const inlineStyle = inlineWrites.get(element)
  return writes || inlineStyle !== undefined
    ? { ...props, ...Object.fromEntries(writes ?? []), inlineStyle }
    : props
}

// React changed these props, and its values replace attributes written for them
export function reactWroteAttributes(
  element: object,
  prior: Record<string, unknown>,
  next: Record<string, unknown>,
) {
  if (!hasElementWrites) return
  const inlineStyle = inlineWrites.get(element)
  if (inlineStyle !== undefined && prior.style !== next.style) {
    const before = Object.entries(objectStyle(prior.style))
    const after = Object.entries(objectStyle(next.style))
    const previous = new Map(before)
    const updated = new Map(after)
    const declarations = new Map(inlineStyle)
    let changed = false
    for (const [name, value] of before) {
      if (updated.get(name) === value) continue
      const entry = reactStyleProperty(name, value)
      if (entry) changed = declarations.delete(entry[0]) || changed
    }
    for (const [name, value] of after) {
      if (previous.get(name) === value) continue
      const entry = reactStyleProperty(name, value)
      if (!entry) continue
      declarations.set(entry[0], { value: entry[1], important: false })
      changed = true
    }
    if (changed) inlineWrites.set(element, declarations)
  }
  const writes = written.get(element)
  if (writes)
    for (const prop of writes.keys()) if (prior[prop] !== next[prop]) writes.delete(prop)
}

function objectStyle(value: unknown): object {
  return typeof value === 'object' && value ? value : {}
}

function styleAttribute(element: object, props: object) {
  const style = inlineWrites.get(element)
  if (style) return inlineStyleText(style)
  if (style === undefined && 'style' in props) {
    const authored = reactInlineStyle(objectStyle(props.style))
    if (authored.size) return inlineStyleText(authored)
  }
  return null
}

function readAttribute(
  element: object,
  source: AttributeSource | undefined,
  name: string,
) {
  if (!source) return null
  if (name === 'style') {
    const style = styleAttribute(element, source.props)
    if (style !== null) return style
  }
  const props = elementFacts(element, source.props)
  const keys = Object.keys(props)
  for (let index = keys.length - 1; index >= 0; index--) {
    const prop = keys[index]!
    if (
      prop === 'style' ||
      prop === 'inlineStyle' ||
      attributeName(prop, source.tag) !== name
    )
      continue
    const value = attributeValue(prop, Reflect.get(props, prop))
    if (value !== null) return value
  }
  return null
}

export function attributes(element: object, source: AttributeSource | undefined) {
  const found = new Map<string, string>()
  if (!source) return found
  for (const [prop, value] of Object.entries(elementFacts(element, source.props))) {
    const name = attributeName(prop, source.tag)
    if (prop === 'style' || prop === 'inlineStyle') continue
    const text = name && attributeValue(prop, value)
    if (name && text !== null && text !== undefined) found.set(name, text)
  }
  const style = styleAttribute(element, source.props)
  if (style !== null) found.set('style', style)
  return found
}

const datasetKey = (name: string) =>
  name.slice(5).replace(/-([a-z])/g, (_, letter: string) => letter.toUpperCase())
const datasetAttribute = (key: string) =>
  'data-' + key.replace(/[A-Z]/g, (letter) => '-' + letter.toLowerCase())

// a url attribute reads as the parsed url; there is no document url to
// resolve a relative one against, and the spec then returns the text as is
function reflectURL(text: string | null) {
  if (text === null) return ''
  return URL.canParse(text) ? new URL(text).href : text
}

export abstract class ElementAttributes extends ElementGeometry {
  abstract readonly dom?: AttributeSource

  // the core restyles the element from its record with these writes
  protected abstract attributesWritten(name: string, previous: string | null): void

  private classes?: DOMTokenList
  private inline?: DOMInlineStyle

  get style() {
    return (this.inline ??= new DOMInlineStyle(
      () =>
        inlineWrites.get(this) ??
        (inlineWrites.has(this)
          ? new Map()
          : reactInlineStyle(
              objectStyle(
                this.dom && 'style' in this.dom.props ? this.dom.props.style : undefined,
              ),
            )),
      (style) => this.writeStyle(style),
      (name, value) => this.container.core.cssMaskSupports?.(name, value) ?? false,
    ))
  }

  private writeStyle(style: InlineStyle | null) {
    if (!this.dom) return
    // perf: moving an element needn't serialize its entire old style each frame.
    const previous = style === null || observing ? this.getAttribute('style') : null
    if (style === null && previous === null) return
    hasElementWrites = true
    inlineWrites.set(this, style)
    this.attributesWritten('style', previous)
  }

  get classList() {
    return (this.classes ??= new DOMTokenList(
      () => this.getAttribute('class'),
      (value) => this.setAttribute('class', value),
    ))
  }

  get className() {
    return this.getAttribute('class') ?? ''
  }

  set className(value: string) {
    this.setAttribute('class', value)
  }

  getAttribute(name: string) {
    return readAttribute(this, this.dom, String(name).toLowerCase())
  }

  hasAttribute(name: string) {
    return readAttribute(this, this.dom, String(name).toLowerCase()) !== null
  }

  getAttributeNames() {
    return [...attributes(this, this.dom).keys()]
  }

  hasAttributes() {
    return attributes(this, this.dom).size > 0
  }

  setAttribute(name: string, value: unknown) {
    if (String(name).toLowerCase() === 'style') this.style.cssText = String(value)
    else this.writeAttribute(String(name).toLowerCase(), String(value))
  }

  removeAttribute(name: string) {
    if (String(name).toLowerCase() === 'style') this.writeStyle(null)
    else this.writeAttribute(String(name).toLowerCase(), undefined)
  }

  toggleAttribute(name: string, force?: boolean) {
    const present = this.hasAttribute(name)
    const next = force ?? !present
    if (next !== present) {
      if (next) this.setAttribute(name, '')
      else this.removeAttribute(name)
    }
    return next
  }

  private writeAttribute(name: string, value: string | undefined) {
    const dom = this.dom
    if (!dom) return
    const previous = this.getAttribute(name)
    if (previous === null && value === undefined) return
    const prop =
      Object.keys(dom.props).find((key) => attributeName(key, dom.tag) === name) ??
      PROP_NAMES[name] ??
      name
    const writes = written.get(this) ?? new Map<string, string | undefined>()
    hasElementWrites = true
    written.set(this, writes)
    writes.set(prop, value)
    this.attributesWritten(name, previous)
  }

  // a live view of the data attributes: writes set and remove them
  get dataset() {
    const map: Record<string, string> = {}
    for (const [name, value] of attributes(this, this.dom))
      if (name.startsWith('data-')) map[datasetKey(name)] = value
    return new Proxy(map, {
      set: (target, key, value) => {
        if (typeof key !== 'string') return false
        this.setAttribute(datasetAttribute(key), value)
        target[key] = String(value)
        return true
      },
      deleteProperty: (target, key) => {
        if (typeof key !== 'string') return false
        this.removeAttribute(datasetAttribute(key))
        delete target[key]
        return true
      },
    })
  }

  // HTMLElement boolean reflection
  get hidden() {
    return this.dom ? this.hasAttribute('hidden') : undefined
  }

  set hidden(value: boolean | undefined) {
    this.toggleAttribute('hidden', Boolean(value))
  }

  get inert() {
    return this.dom ? this.hasAttribute('inert') : undefined
  }

  set inert(value: boolean | undefined) {
    this.toggleAttribute('inert', Boolean(value))
  }

  // HTMLElement enumerated reflection
  get dir() {
    if (!this.dom) return undefined
    const value = this.getAttribute('dir')?.toLowerCase()
    return value === 'ltr' || value === 'rtl' || value === 'auto' ? value : ''
  }

  set dir(value: string | undefined) {
    this.setAttribute('dir', String(value))
  }

  // HTMLAnchorElement and HTMLAreaElement reflection
  get href() {
    return this.anchor ? reflectURL(this.getAttribute('href')) : undefined
  }

  get target() {
    return this.anchor ? (this.getAttribute('target') ?? '') : undefined
  }

  get rel() {
    return this.anchor ? (this.getAttribute('rel') ?? '') : undefined
  }

  get download() {
    return this.anchor ? (this.getAttribute('download') ?? '') : undefined
  }

  private get anchor() {
    return this.dom?.tag === 'a' || this.dom?.tag === 'area'
  }
}
