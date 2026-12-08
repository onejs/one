import { createElement, Fragment, type ReactElement } from 'react'
import { createAtomicStyles } from './atomic'
import { expandProperty, isHitSlopSide, type hitSlopSides, type Scalar } from './expand'
import { insert, prefix } from './sheets'
import type { StyleCSSProperties as CSSProperties } from '../jsx'
import type { Atom, CompiledStyleEntry, StyleSlot } from './types'

export type { StyleSlot }

export { prefix as styleSheetPrefix } from './sheets'

export type ServerStyleSink = {
  collect(atoms: readonly StyleSlot[]): void
  markEmitted(atoms: readonly StyleSlot[]): void
}

let serverStyleSink: ServerStyleSink | undefined

// server-only document renderer registers a request-scoped sink so `{...style()}`
// spreads on raw elements emit their runtime rules into the SSR/SSG head too.
export function setServerStyleSink(sink: ServerStyleSink | undefined) {
  serverStyleSink = sink
}

// one class per longhand and condition. names hash the property, condition and
// value (tamagui `getCSSStylesAtomic.ts`, minus its readable property prefix),
// so a state or breakpoint change never renames a class. conditions add no
// specificity: `:where()` for states and `@media` for queries, ordered only by
// where each bucket's rules sit in the document (tamagui `getSplitStyles.tsx` condition ranks).

type ConditionalValue<Value> =
  | Value
  | ({ default?: Value } & { [condition: string]: Value | undefined })

export type StyleProperties = {
  [Property in keyof CSSProperties]?: ConditionalValue<CSSProperties[Property]>
} & { [variable: `--${string}`]: ConditionalValue<Scalar> | undefined } & {
  [Property in keyof HitSlopStyle]?: ConditionalValue<HitSlopStyle[Property]>
} & {
  borderCurve?: ConditionalValue<'continuous' | 'circular'>
  appRegion?: ConditionalValue<'none' | 'drag' | 'no-drag'>
}

type LengthUnit =
  | 'px'
  | 'cm'
  | 'mm'
  | 'q'
  | 'in'
  | 'pc'
  | 'pt'
  | 'em'
  | 'rem'
  | 'ex'
  | 'rex'
  | 'cap'
  | 'rcap'
  | 'ch'
  | 'rch'
  | 'ic'
  | 'ric'
  | 'lh'
  | 'rlh'
  | `${'' | 's' | 'l' | 'd'}v${'w' | 'h' | 'i' | 'b' | 'min' | 'max'}`
  | `cq${'w' | 'h' | 'i' | 'b' | 'min' | 'max'}`
type HitSlopLength =
  | '0'
  | `${number}${LengthUnit}`
  | `var(--${string})`
  | `${'calc' | 'min' | 'max' | 'clamp'}(${string})`
  | 'inherit'
  | 'initial'
  | 'unset'
  | 'revert'
  | 'revert-layer'
type HitSlopStyle = {
  '--one-hit-slop'?: number | HitSlopLength | `${HitSlopLength} ${string}`
} & { [Side in (typeof hitSlopSides)[number]]?: number | HitSlopLength }

export type InlineStyle = CSSProperties & HitSlopStyle

export type StylePiece = Piece

// a piece spreads onto any element as `{...style(card)}`: className is its only
// own enumerable property, and reading it inserts the piece's rules on the client
interface Piece {
  readonly className: string
}

class Piece {
  readonly #slots: ReadonlyMap<string, StyleSlot>
  #atoms: readonly StyleSlot[] | undefined
  #compiledClassId: number | undefined
  constructor(slots: ReadonlyMap<string, StyleSlot>, compiledClassId?: number) {
    this.#slots = slots
    this.#compiledClassId = compiledClassId
    let className: string | undefined
    Object.defineProperty(this, 'className', {
      enumerable: true,
      get: () => {
        const atoms = Piece.atoms(this)
        if (className === undefined) {
          if (!server) insert(atoms)
          className = styleClassName(atoms)
        }
        if (server) serverStyleSink?.collect(atoms)
        return className
      },
    })
  }
  static slots(piece: Piece) {
    return piece.#slots
  }
  static compiled(piece: Piece) {
    return piece.#compiledClassId !== undefined
  }
  static atoms(piece: Piece) {
    return (piece.#atoms ??= resolveAtoms(piece.#slots.values()))
  }
}

export type StyleArgument = StyleProperties | StylePiece | false | null | undefined

export type StyleInput =
  | StylePiece
  | InlineStyle
  | false
  | null
  | undefined
  | readonly StyleInput[]

// the bundler names the platform: web, ios or android
const platformName = process.env.ONE_PLATFORM
const server =
  (platformName === 'web' || platformName === undefined) &&
  typeof document === 'undefined'

const configuredMedia = process.env.ONE_STYLE_MEDIA
const { buckets, compile, configure, materialize } = /* @__PURE__ */ (() =>
  createAtomicStyles(
    platformName,
    configuredMedia ? JSON.parse(configuredMedia) : undefined,
  ))()

function styleClassName(atoms: readonly StyleSlot[], inline?: InlineStyle) {
  const classes = atoms.map((atom) => atom.className)
  if (
    platformName === 'web' &&
    (atoms.some((atom) => isHitSlopSide(atom.property)) ||
      (inline && Object.keys(inline).some(isHitSlopSide)))
  )
    classes.push('one-hit-slop')
  return classes.join(' ')
}

// named media queries; their order is their precedence. call before any style()
export function configureStyle(config: { media: Record<string, string> }) {
  configure(config.media)
}

export function compiledStyle(
  entries: readonly CompiledStyleEntry[],
  development?: boolean,
  compiledClassId?: number,
): StylePiece {
  const slots = new Map<string, StyleSlot>()
  for (const entry of entries) {
    const [slot, className, value] = entry
    const separator = slot.indexOf('|')
    const property = slot.slice(0, separator)
    slots.set(
      slot,
      entry.length === 4
        ? {
            className,
            property,
            rule: value,
            bucket: entry[3],
            delivery: development ? 'development' : undefined,
          }
        : {
            className,
            property,
            condition: slot.slice(separator + 1),
            value,
            delivery: 'stylesheet',
          },
    )
  }
  return new Piece(slots, compiledClassId)
}

const runtimeAtoms = new WeakMap<StyleSlot, Atom>()

function resolveAtoms(slots: Iterable<StyleSlot>) {
  const atoms = [...slots]
  if (platformName !== 'web' || !atoms.some(({ delivery }) => !delivery)) return atoms
  const properties = new Set<string>()
  for (const { property, delivery } of atoms) if (!delivery) properties.add(property)
  // keep every condition of a runtime property in the same ordered stylesheet
  // without reordering extracted classes used on other elements
  return atoms.map((atom) => {
    if (!properties.has(atom.property)) return atom
    let runtime = runtimeAtoms.get(atom)
    if (!runtime) {
      const className = atom.className + 'r'
      runtime =
        atom.delivery === 'stylesheet'
          ? materialize(atom, className)
          : {
              className,
              property: atom.property,
              rule: atom.rule.replace('.' + atom.className, '.' + className),
              bucket: atom.bucket,
            }
      buckets.add(runtime.bucket)
      runtimeAtoms.set(atom, runtime)
    }
    return runtime
  })
}

// style(card, dense && compact, { padding: 8 }) merges forward like a style
// array, except that every plain object becomes classes too
export function style(...inputs: StyleArgument[]): StylePiece {
  return mergeStyle(inputs)
}

export function compiledStyleComposition(
  id: number,
  ...inputs: StyleArgument[]
): StylePiece {
  return mergeStyle(inputs, id)
}

function mergeStyle(inputs: StyleArgument[], id?: number): StylePiece {
  const present = inputs.filter((input) => !!input)
  if (present.length === 1 && present[0] instanceof Piece) return present[0]
  const slots = new Map<string, StyleSlot>()
  for (const input of present) {
    if (input instanceof Piece) {
      if (id !== undefined && !Piece.compiled(input)) id = undefined
      for (const [slot, atom] of Piece.slots(input)) {
        slots.delete(slot)
        slots.set(slot, atom)
      }
    } else {
      id = undefined
      compile(input, slots)
    }
  }
  return new Piece(slots, id)
}

// server only: hoisted style elements react merges into one per bucket, with
// an empty one per known bucket first so the buckets reach the head in order
export function styleTags(list: readonly StyleSlot[] | undefined): ReactElement | null {
  if (!server || !list?.some(({ delivery }) => !delivery)) return null
  serverStyleSink?.markEmitted(list)
  const order = [...buckets].sort((a, b) => a - b)
  return createElement(
    Fragment,
    null,
    ...order.map((bucket) =>
      createElement(
        'style',
        {
          key: bucket,
          href: `${prefix}${bucket.toString(36)}`,
          precedence: `${prefix}${bucket.toString(36)}`,
        },
        '',
      ),
    ),
    ...list.flatMap(({ className, rule, bucket, delivery }) =>
      bucket === undefined || delivery
        ? []
        : createElement(
            'style',
            {
              key: className,
              href: className,
              precedence: `${prefix}${bucket.toString(36)}`,
            },
            rule,
          ),
    ),
  )
}

export type ResolvedStyle = {
  className?: string
  style?: InlineStyle
  atoms?: readonly StyleSlot[]
}

const resolvedPieces = new WeakMap<Piece, ResolvedStyle>()
const EMPTY_RESOLVED: ResolvedStyle = {}

function resolveSinglePiece(piece: Piece): ResolvedStyle {
  let resolved = resolvedPieces.get(piece)
  if (!resolved) {
    resolved = { className: piece.className, atoms: Piece.atoms(piece) }
    resolvedPieces.set(piece, resolved)
  } else if (server && resolved.atoms) {
    serverStyleSink?.collect(resolved.atoms)
  }
  return resolved
}

function hasHitSlopKey(inline: InlineStyle): boolean {
  for (const name in inline) {
    if (
      Object.hasOwn(inline, name) &&
      (name === '--one-hit-slop' || isHitSlopSide(name))
    ) {
      return true
    }
  }
  return false
}

function isList(input: StyleInput): input is readonly StyleInput[] {
  return Array.isArray(input)
}

function flatten(input: StyleInput, out: (StylePiece | InlineStyle)[]) {
  if (!input) return
  if (isList(input)) for (const item of input) flatten(item, out)
  else out.push(input)
}

function isScalar(value: unknown): value is Scalar {
  return typeof value === 'string' || typeof value === 'number'
}

// merge forward: left to right, the last value wins per property and condition.
// plain objects stay inline; an inline value beats every class, so it drops the
// classes for its longhands, and a later piece drops the inline longhands it sets
export function resolveStyle(input: StyleInput): ResolvedStyle {
  if (!input) return EMPTY_RESOLVED
  if (input instanceof Piece) return resolveSinglePiece(input)
  if (!isList(input)) {
    if (!hasHitSlopKey(input)) return { style: input }
  }
  const items: (StylePiece | InlineStyle)[] = []
  flatten(input, items)
  if (items.length === 0) return EMPTY_RESOLVED
  if (items.length === 1 && items[0] instanceof Piece) {
    return resolveSinglePiece(items[0])
  }
  if (!items.some((item) => item instanceof Piece)) {
    const inline = isList(input)
      ? items.length === 1
        ? items[0]!
        : Object.assign({}, ...items)
      : input
    if (!hasHitSlopKey(inline)) return { style: inline }
  }
  const classes = new Map<string, StyleSlot>()
  const inline: InlineStyle = {}
  for (const item of items) {
    if (item instanceof Piece) {
      for (const [slot, atom] of Piece.slots(item)) {
        classes.delete(slot)
        classes.set(slot, atom)
        Reflect.deleteProperty(inline, atom.property)
      }
      continue
    }
    for (const [property, value] of Object.entries(item)) {
      if (!isScalar(value)) continue
      const longhands = expandProperty(property, value)
      if (!longhands && (property === '--one-hit-slop' || isHitSlopSide(property)))
        throw new Error(`style(): invalid ${property}: ${value}`)
      for (const [longhand, part] of Object.entries(longhands ?? { [property]: value })) {
        Reflect.set(inline, longhand, part)
        for (const [slot, atom] of classes)
          if (atom.property === longhand) classes.delete(slot)
      }
    }
  }
  const list = resolveAtoms(classes.values())
  if (!server) insert(list)
  else serverStyleSink?.collect(list)
  return {
    className: styleClassName(list, inline) || undefined,
    style: Object.keys(inline).length ? inline : undefined,
    atoms: list,
  }
}
