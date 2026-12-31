import { resolveStyleURLs } from '../../../../one-v3/src/platform/nativeImageSource'
import { writeUtf8 } from '../../web/client'
import { REACT_PROP_TYPES, REACT_PROPS } from '../../web/dom-events'
import { cssPropertyName, type InlineStyle } from './dom-inline-style'
import { DOM_ROUTE_INDEX } from './dom-route-record'
import { surfaceTables, type ClassTable } from './surface-tables'
import type { PeachCore } from '../../web/coreContract'

// element_state.h: the element record's listen words. a routed type's
// handler sets its peach_dom_event bit in the capture or bubble word, and a
// key or scroll handler sets its bit in the third
export const ReactListenOther = { keys: 1, scroll: 2 } as const
export type ReactListen = { capture: number; bubble: number; other: number }
export const NO_REACT_LISTEN: ReactListen = { capture: 0, bubble: 0, other: 0 }
// a handler prop's word (0 capture, 1 bubble, 2 other) and bit
const REACT_LISTEN = new Map<string, readonly [0 | 1 | 2, number]>()
for (const [prop, type] of REACT_PROP_TYPES) {
  const index = DOM_ROUTE_INDEX.get(type)
  if (index !== undefined)
    REACT_LISTEN.set(prop, [prop === REACT_PROPS[type]!.capture ? 0 : 1, 1 << index])
  else if (type === 'keydown' || type === 'keyup')
    REACT_LISTEN.set(prop, [2, ReactListenOther.keys])
  else if (type === 'scroll' || type === 'scrollend')
    REACT_LISTEN.set(prop, [2, ReactListenOther.scroll])
}

const TAG = 1
const ID = 2
const CLASS = 4
const ATTRIBUTES = 8
const INLINE = 16
const VIRTUAL = 32
const SVG = 64
const SVG_PLACEMENT = 128
const CLASS_DEFINITION = 256
const CLASS_REFERENCE = 512
const INLINE_SUFFIX = 1024
const LISTEN = 2048
const STATE = 4096
const RESIDENT_CLASS = 8192
const TEXT_REFERENCE = 0xfffffffe
const SHARED_TEXT_MIN_LENGTH = 48

const svgAttributes = Object.fromEntries(
  'clipPath clipRule fillRule stopColor stopOpacity strokeLinecap strokeLinejoin strokeMiterlimit strokeWidth strokeDasharray strokeDashoffset fillOpacity strokeOpacity maskType transformOrigin'
    .split(' ')
    .map((name) => [name, cssPropertyName(name)]),
)

export type ElementFacts = {
  id?: string
  className?: string
  style?: object
  inlineStyle?: InlineStyle | null
}

function isObjectRecord(value: unknown): value is Readonly<Record<string, unknown>> {
  return typeof value === 'object' && value !== null
}

const authored = (name: string) =>
  name === 'className' ||
  name === 'id' ||
  name === 'style' ||
  name === 'inlineStyle' ||
  name === 'children'

// whether two prop sets write the same attributes and React handler bits:
// values compare as written, a handler by its presence
function sameAttributes(
  next: Readonly<Record<string, unknown>>,
  prior: Readonly<Record<string, unknown>>,
) {
  if (next === prior) return true
  let count = 0
  for (const name in next) {
    if (authored(name)) continue
    ++count
    const value = next[name]
    const before = prior[name]
    if (value === before) continue
    if (typeof value === 'function') {
      if (typeof before !== 'function') return false
    } else if (Array.isArray(value)) {
      if (
        !Array.isArray(before) ||
        value.length !== before.length ||
        value.some((item, index) => item !== before[index])
      )
        return false
    } else return false
  }
  for (const name in prior) if (!authored(name)) --count
  return count === 0
}

// whether two inline style objects declare the same values
function sameDeclarations(next: object | undefined, prior: object | undefined) {
  if (next === prior) return true
  if (!isObjectRecord(next) || !isObjectRecord(prior)) return false
  let count = 0
  for (const name in next) {
    ++count
    if (next[name] !== prior[name]) return false
  }
  for (const _ in prior) --count
  return count === 0
}

type CoreCssCaps = {
  residentV2: boolean
  residentV1: boolean
  sharedText: boolean
}
const coreCssCaps = new WeakMap<object, CoreCssCaps>()

function getCoreCssCaps(core: Pick<PeachCore, 'extension'>): CoreCssCaps {
  let caps = coreCssCaps.get(core)
  if (!caps) {
    caps = {
      residentV2: core.extension('resident-css-classes-v2') === 1,
      residentV1: core.extension('resident-css-classes-v1') === 1,
      sharedText: core.extension('css-commit-text-v1') === 1,
    }
    coreCssCaps.set(core, caps)
  }
  return caps
}

export class CssRecords {
  private bytes = new Uint8Array(4096)
  private view = new DataView(this.bytes.buffer)
  private offset = 0
  private readonly strings = new Map<string, { start: number; length: number }>()
  private readonly classes: ClassTable = new Map()
  private readonly resident?: ClassTable
  private readonly classLimit: number
  private readonly sharedText: boolean
  listen?: ReactListen
  private readonly freshElements = new Map<
    string,
    Map<string | undefined, { offset: number; length: number }>
  >()
  private readonly listenScratch: [number, number, number] = [0, 0, 0]

  constructor(
    private readonly core?: Pick<PeachCore, 'extension'>,
    surface = 0,
  ) {
    const caps = core ? getCoreCssCaps(core) : undefined
    const v2 = surface > 0 && !!caps?.residentV2
    this.classLimit = v2 ? 1024 : 128
    this.sharedText = !!caps?.sharedText
    if (core && (v2 || (surface && caps?.residentV1)))
      this.resident = surfaceTables(core, surface).classes
  }

  reset() {
    this.offset = 0
    this.strings.clear()
    this.classes.clear()
    this.freshElements.clear()
  }

  commitClasses() {
    if (this.resident) for (const entry of this.classes.values()) entry.committed = true
  }

  private classRecord(name: string | undefined) {
    if (this.core && name && name.length >= 8 && name.length <= 4096) {
      const scope = this.resident ? RESIDENT_CLASS : 0
      const reserved = this.resident?.get(name)
      const known = this.classes.get(name) ?? (reserved?.committed ? reserved : undefined)
      if (known) {
        this.word(known.id)
        return CLASS | CLASS_REFERENCE | scope
      }
      const next = reserved ?? { id: (this.resident ?? this.classes).size + 1 }
      if (next.id <= this.classLimit) {
        this.classes.set(name, next)
        this.resident?.set(name, next)
        this.word(next.id)
        this.text(name)
        return CLASS | CLASS_DEFINITION | scope
      }
    }
    this.text(name)
    return CLASS
  }

  get length() {
    return this.offset
  }

  data() {
    return this.bytes.subarray(0, this.offset)
  }

  append(bytes: Uint8Array | string) {
    this.align()
    // resource URLs may already be encoded in an attribute, but commands need an aligned offset.
    const text = typeof bytes === 'string'
    if (text && bytes.length >= SHARED_TEXT_MIN_LENGTH && this.strings.size) {
      const previous = this.strings.get(bytes)
      if (previous) return this.copyText(previous)
    }
    const start = this.reserve(text ? bytes.length * 3 : bytes.length)
    if (text) this.offset = start + writeUtf8(bytes, this.bytes, start)
    else this.bytes.set(bytes, start)
    return start
  }

  private align() {
    this.offset = (this.offset + 7) & ~7
  }

  private grow(needed: number) {
    const next = new Uint8Array(Math.max(needed, this.bytes.length * 2))
    next.set(this.bytes)
    this.bytes = next
    this.view = new DataView(next.buffer)
  }

  private reserve(length: number) {
    const start = this.offset
    const next = start + length
    if (next > this.bytes.length) this.grow(next)
    this.offset = next
    return start
  }

  private word(value: number) {
    const start = this.offset
    const next = start + 4
    if (next > this.bytes.length) this.grow(next)
    this.view.setUint32(start, value, true)
    this.offset = next
  }

  private copyText({ start, length }: { start: number; length: number }) {
    const at = this.reserve(length)
    this.bytes.copyWithin(at, start, start + length)
    return at
  }

  private text(value: string | undefined) {
    if (value === undefined) {
      this.word(0xffffffff)
      return
    }
    const share = value.length >= SHARED_TEXT_MIN_LENGTH
    const previous = share ? this.strings.get(value) : undefined
    if (previous) {
      if (this.sharedText) {
        this.word(TEXT_REFERENCE)
        this.word(previous.start)
        this.word(previous.length)
        return
      }
      this.word(previous.length)
      this.copyText(previous)
      return
    }
    const lengthAt = this.reserve(4 + value.length * 3)
    const start = lengthAt + 4
    const length = writeUtf8(value, this.bytes, start)
    this.view.setUint32(lengthAt, length, true)
    this.offset = start + length
    if (share) this.strings.set(value, { start, length })
  }

  svgPlacement(reference: number, parent: number, order: number) {
    this.align()
    const start = this.offset
    this.word(SVG | SVG_PLACEMENT)
    this.word(reference)
    this.word(parent)
    this.word(order)
    return start
  }

  inlineSuffix(
    style: Readonly<Record<string, string>>,
    keys: readonly string[],
    retained: number,
  ) {
    this.align()
    const start = this.offset
    this.word(retained ? INLINE | INLINE_SUFFIX : INLINE)
    if (retained) this.word(retained)
    this.word(keys.length - retained)
    for (let index = retained; index < keys.length; ++index) {
      const name = keys[index]!
      this.declaration(name, style[name]!)
    }
    return start
  }

  private declaration(name: string, value: string | number, important = false) {
    this.text(name)
    const numeric = typeof value === 'number'
    this.word(important ? 2 : Number(numeric))
    if (numeric) {
      const at = this.reserve(8)
      this.view.setFloat64(at, value, true)
    } else this.text(resolveStyleURLs(value))
  }

  private declarations(style: object) {
    const countAt = this.reserve(4)
    let count = 0
    if (isObjectRecord(style)) {
      for (const name in style) {
        const entry = style[name]
        const value = Array.isArray(entry) ? String(entry) : entry
        if (typeof value === 'number') {
          if (!Number.isFinite(value)) continue
        } else if (typeof value !== 'string') continue
        ++count
        this.declaration(name, value)
      }
    }
    this.view.setUint32(countAt, count, true)
  }

  private attributes(
    facts: ElementFacts,
    svg: boolean,
    listen: [number, number, number],
    fresh: boolean,
  ) {
    const countAt = this.reserve(4)
    let count = 0
    const record: unknown = facts
    if (isObjectRecord(record))
      for (const name in record) {
        if (authored(name)) continue
        const value = record[name]
        const typed = typeof value
        let text: string
        if (typed === 'function') {
          const bit = REACT_LISTEN.get(name)
          if (bit) listen[bit[0]] |= bit[1]
          continue
        }
        if (typed === 'string' || typed === 'number') text = String(value)
        else if (typed === 'boolean') {
          const reflected = name.startsWith('aria-') || name.startsWith('data-')
          if (!value && !reflected) continue
          text = reflected ? String(value) : ''
        } else if (svg && name === 'strokeDasharray' && Array.isArray(value))
          text = String(value)
        else continue
        ++count
        this.text(svg ? (svgAttributes[name] ?? name) : name === 'htmlFor' ? 'for' : name)
        this.text(text)
      }
    // a new element has no attributes or listeners to clear.
    if (fresh && !count) this.offset = countAt
    else this.view.setUint32(countAt, count, true)
    const flags = count || !fresh ? ATTRIBUTES : 0
    if (!fresh || listen[0] || listen[1] || listen[2]) return flags | LISTEN
    this.listen = NO_REACT_LISTEN
    return flags
  }

  // what only the host knows about an element (element_state.h)
  state(bits: number) {
    this.align()
    const start = this.offset
    this.word(STATE)
    this.word(bits)
    return start
  }

  freshElement(tag: string, facts: ElementFacts & { ref?: unknown }, simpleOnly = true) {
    if (simpleOnly) {
      const { className, ref } = facts
      if (
        facts.style === undefined &&
        facts.inlineStyle === undefined &&
        (className === undefined || typeof className === 'string') &&
        typeof ref !== 'number' &&
        typeof ref !== 'string' &&
        ref !== true
      ) {
        let byClass = this.freshElements.get(tag)
        if (!byClass) this.freshElements.set(tag, (byClass = new Map()))
        const existing = byClass.get(className)
        if (existing) return existing
        this.align()
        const offset = this.reserve(4)
        this.text(tag)
        const flags = TAG | (className === undefined ? 0 : this.classRecord(className))
        this.view.setUint32(offset, flags, true)
        const recipe = { offset, length: this.offset - offset }
        if (!(flags & CLASS_DEFINITION) && byClass.size < 512)
          byClass.set(className, recipe)
        return recipe
      }
    }
    const offset = this.element(tag, facts, undefined, false, undefined, true)!
    return { offset, length: this.offset - offset }
  }

  elementBytes(
    tag: string,
    next: ElementFacts,
    prior?: ElementFacts,
    virtual = false,
    svgReference?: number,
  ): Uint8Array | undefined {
    this.reset()
    const offset = this.element(tag, next, prior, virtual, svgReference)
    return offset === undefined ? undefined : this.bytes.subarray(offset, this.offset)
  }

  element(
    tag: string,
    next: ElementFacts,
    prior?: ElementFacts,
    virtual = false,
    svgReference?: number,
    fresh = false,
  ): number | undefined {
    const priorOffset = this.offset
    this.listen = undefined
    this.align()
    const start = this.reserve(4)
    let flags = virtual ? VIRTUAL : 0
    if (svgReference !== undefined) {
      flags |= SVG
      this.word(svgReference)
    }
    if (!prior) {
      flags |= TAG
      this.text(tag)
    }
    const replace = !prior && !fresh
    if (replace || next.id !== prior?.id) {
      flags |= ID
      this.text(next.id)
    }
    if (replace || next.className !== prior?.className)
      flags |= this.classRecord(next.className)
    // the core compares the full list with the attributes it holds
    const listen = this.listenScratch
    listen[0] = 0
    listen[1] = 0
    listen[2] = 0
    if (!prior || !sameAttributes(next, prior)) {
      flags |= this.attributes(next, svgReference !== undefined, listen, fresh && !prior)
    }
    if (
      prior
        ? next.inlineStyle !== prior.inlineStyle ||
          (next.inlineStyle === undefined && !sameDeclarations(next.style, prior.style))
        : next.inlineStyle !== undefined || next.style !== undefined
    ) {
      flags |= INLINE
      if (next.inlineStyle === undefined) this.declarations(next.style ?? {})
      else if (next.inlineStyle === null) this.word(0)
      else {
        // perf: a style write keeps earlier entries by reference. keep that prefix
        // in the cascade and avoid resending attributes and listeners on every move.
        const entries = next.inlineStyle.entries()
        let entry = entries.next()
        let retained = 0
        if (prior?.inlineStyle) {
          for (const [name, declaration] of prior.inlineStyle) {
            if (entry.done || entry.value[0] !== name || entry.value[1] !== declaration)
              break
            retained++
            entry = entries.next()
          }
        }
        if (retained) {
          flags |= INLINE_SUFFIX
          this.word(retained)
        }
        this.word(next.inlineStyle.size - retained)
        for (; !entry.done; entry = entries.next()) {
          const [name, { value, important }] = entry.value
          this.declaration(name, value, important)
        }
      }
    }
    if (flags & LISTEN) {
      this.word(listen[0])
      this.word(listen[1])
      this.word(listen[2])
      this.listen = { capture: listen[0], bubble: listen[1], other: listen[2] }
    }
    if (!flags) {
      this.offset = priorOffset
      return
    }
    this.view.setUint32(start, flags, true)
    return start
  }
}
