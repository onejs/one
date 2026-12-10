import { LAYOUT_KEYS, type LayoutKind } from '@one/runtime/core/style/layout-keys'
import {
  enumMembers,
  styleField,
  styleKeyOf,
  styleSchemaFingerprint,
} from '@one/runtime/core/style/schema'
import { validateVector } from '@one/runtime/core/vector/record'
import {
  HANDLE_GENERATIONS,
  handleHigh,
  handleLow,
  handleOf,
} from '@one/runtime/core/web/handle'
import { polylineRecord, readPolylineRecord } from '@one/runtime/core/web/polyline-record'
import { KERNEL_OP, type Kernel } from '@one/runtime/value/kernelContract'
import {
  accessibilityAttributes,
  readAccessibilityRecord,
} from '@one/runtime/web/accessibility-record'
import { readStyleRecord, type RecordEntry } from '@one/runtime/web/client'
import {
  EventType,
  ScrollOrigin,
  ScrollPhase,
  NODE_NONE,
  NodeKind,
  Observe,
  PeachError,
  PeachStatus,
  Personality,
  Ellipsize,
  ScrollFlag,
  TextMetrics,
  GestureState,
  CompositionKind,
  STYLE_ENTRY_BYTES,
  StyleUnit,
  ResourceState,
  SelectorQuery,
  type PeachResourceInfo,
  type PeachScrollTarget,
  type PeachIntersection,
  type PeachHtmlGeometry,
  type ScrollAlign,
  type PeachCore,
  type PeachDevice,
  type PeachEvent,
  type PeachNode,
  type PeachRecognizer,
  type PeachNodeGeometry,
  type PeachRect,
  type PeachResource,
  type PeachSurface,
  type PeachTxn,
  type MotionScroll,
  type RecognizerDesc,
  type ParagraphProps,
  type PolylineProps,
  type RecognizerGroup,
  type ScrollProps,
  type NestedScrollHandler,
  type NestedScrollRequest,
  type NestedScrollResult,
} from '@one/runtime/web/coreContract'
import { readArenaConfig } from '../../../one-v3/src/platform/gesture/gestureConfig'
import { vectorSvg } from '../vector/dom'
import {
  ArenaPhase,
  createGestureModule,
  GestureArena,
  NestedScrollArena,
} from './gesture-arena'
import { polylineSvg } from './polyline-svg'
import type {
  ArenaConfig,
  Touch,
} from '../../../one-v3/src/platform/gesture/gestureContract'
import type { validKernel } from '@one/runtime/kernel/kernel'
import type { runKernel } from '@one/runtime/kernel/run-kernel'
import type { AccessibilityProps } from '@one/runtime/web/coreContract'

// tier 1 of the light web (specs/peach/light-web.md): the core ABI's nodes as
// DOM elements styled by CSS, with the browser's own layout, text, scrolling,
// image loading and input. the transaction rules are node_table.cpp's, so a
// client sees the same statuses on every tier.

type Authored = { unit: number; value: number }
type Stage = { parent: number; children: number[]; live: boolean; changed: boolean }

type Slot = {
  generation: number
  state: 'free' | 'speculative' | 'live'
  kind: NodeKind
  surface: PeachSurface
  parent: number
  children: number[]
  element: HTMLElement | null
  paint: SVGSVGElement | null
  css: Map<string, string> | null
  tintLayer: { element: HTMLElement; mask: string; color: string } | null
  layout: Map<number, Authored>
  authored?: Map<number, RecordEntry>
  fill: string
  color: string
  fontSize: number
  text: string
  // the paragraph's numberOfLines, 0 for unlimited
  lines: number
  observe: number
  image: PeachResource
  resize: number
  tint: string
  scroll: number
  previous: PeachRect | null
  // the closure motion extension's kernel and the translateY it presented last
  motion: (Kernel & { output: number; scroll?: MotionScroll }) | null
  translateY: number
}

type Surface = {
  id: PeachSurface
  element: HTMLElement
  container: number
  root: PeachNode
  txn: DomTxn | null
  device: PeachDevice
  arena: GestureArena
  // the pointers down in order, each with the recognizers on its hit path
  contacts: Map<number, Touch & { path: number[] }>
}

type Resource = { url: string; refs: number; users: number; image?: HTMLImageElement }

// a recognizer's record, generational as a node's slot; tag names it to the
// arena while live
type Recognizer = {
  generation: number
  state: 'free' | 'speculative' | 'live'
  slot: number
  tag: number
  enabled: boolean
}

// a validated recognizer record; relations stay handles until commit
type RecognizerChange = {
  config: ArenaConfig
  relations: [PeachRecognizer[], PeachRecognizer[], PeachRecognizer[]]
  groups: RecognizerGroup[]
}

type Command =
  | { op: 'insert'; node: PeachNode; parent: PeachNode; before: PeachNode }
  | { op: 'remove'; node: PeachNode }
  | { op: 'release'; node: PeachNode }

type Payload =
  | { type: 'style'; node: PeachNode; entries: RecordEntry[]; replace: boolean }
  | { type: 'text'; node: PeachNode; text: string }
  | { type: 'accessibility'; node: PeachNode; props: AccessibilityProps }
  | { type: 'image'; node: PeachNode; resource: PeachResource }
  | { type: 'scroll'; node: PeachNode; flags: number }
  | { type: 'paragraph'; node: PeachNode; lines: number }
  | { type: 'polyline'; node: PeachNode; line: PolylineProps | null }
  | { type: 'vector'; node: PeachNode; record: Uint8Array }
  | { type: 'observe'; node: PeachNode; bits: number }
  | {
      type: 'recognizer'
      node: PeachNode
      index: number
      op: 'add' | 'set'
      change: RecognizerChange
    }
  | { type: 'recognizer'; node: PeachNode; index: number; op: 'remove' }

const LAYOUT = new Map<number, { key: string; kind: LayoutKind }>(
  LAYOUT_KEYS.map(([key, kind]) => [styleField(key), { key, kind }]),
)
const FIELD = Object.fromEntries(LAYOUT_KEYS.map(([key]) => [key, styleField(key)]))
const FONT_SIZE = styleField('fontSize')
const BACKGROUND = styleField('backgroundColor')
const COLOR = styleField('color')
const RESIZE = styleField('resizeMode')
const TINT = styleField('tintColor')
const POINTER_EVENTS = styleField('pointerEvents')
const APP_REGION = styleField('appRegion')
const Z_INDEX = styleField('zIndex')
const CSS_LAYOUT = styleField('_cssLayout')
const DIMENSIONS = new Map([
  [FIELD.width!, 'width'],
  [FIELD.height!, 'height'],
  [FIELD.minWidth!, 'min-width'],
  [FIELD.minHeight!, 'min-height'],
  [FIELD.maxWidth!, 'max-width'],
  [FIELD.maxHeight!, 'max-height'],
])
// react native's resize modes as background placement, by ordinal: cover,
// contain, stretch, and the image's own size (pixels as points) centered or
// tiled from the origin
const PLACEMENT = [
  { position: 'center', size: 'cover', repeat: 'no-repeat' },
  { position: 'center', size: 'contain', repeat: 'no-repeat' },
  { position: '0 0', size: '100% 100%', repeat: 'no-repeat' },
  { position: 'center', size: 'auto', repeat: 'no-repeat' },
  { position: '0 0', size: 'auto', repeat: 'repeat' },
]

// react native's box defaults on top of css: yoga's flex column, relative
// position, zero minimum size and black zero-width borders
const BOX: Record<string, string> = {
  'box-sizing': 'border-box',
  display: 'flex',
  'flex-direction': 'column',
  'align-items': 'stretch',
  'align-content': 'flex-start',
  'justify-content': 'flex-start',
  'flex-wrap': 'nowrap',
  position: 'relative',
  'min-width': '0',
  'min-height': '0',
  'border-color': 'black',
  'border-style': 'solid',
}
const BOX_ENTRIES = Object.entries(BOX)
const SIDES = ['top', 'right', 'bottom', 'left'] as const

function fail(status: PeachStatus, message: string): never {
  throw new PeachError(status, message)
}

function validEntry(entry: RecordEntry): boolean {
  if (!entry.value.every(Number.isFinite)) return false
  const [value] = entry.value
  const layout = LAYOUT.get(entry.field)
  if (!layout) {
    if (entry.field === CSS_LAYOUT)
      return (
        entry.unit === StyleUnit.unset || (entry.unit === StyleUnit.number && value === 1)
      )
    if (entry.field === Z_INDEX)
      return entry.unit === StyleUnit.unset || entry.unit === StyleUnit.number
    if (entry.field === POINTER_EVENTS || entry.field === APP_REGION)
      return (
        entry.unit === StyleUnit.unset ||
        (entry.unit === StyleUnit.number &&
          Number.isInteger(value) &&
          value >= 0 &&
          value <
            enumMembers(entry.field === APP_REGION ? 'appRegion' : 'pointerEvents')
              .length)
      )
    if (entry.field === TINT && entry.unit === StyleUnit.unset) return true
    if (entry.unit !== StyleUnit.number) return false
    // none is the engine's ios image path
    if (entry.field === RESIZE) return Number.isInteger(value) && value >= 0 && value < 5
    if (entry.field === FONT_SIZE) return value >= 0 && value <= 256
    if (entry.field === BACKGROUND || entry.field === COLOR || entry.field === TINT)
      return entry.value.every((channel) => channel >= 0 && channel <= 1)
    return false
  }
  const { kind } = layout
  switch (entry.unit) {
    case StyleUnit.unset:
      return true
    case StyleUnit.number: {
      if (kind === 'number') return true
      const key = styleKeyOf(entry.field)
      return (
        kind === 'ordinal' &&
        key !== undefined &&
        Number.isInteger(value) &&
        value >= 0 &&
        value < enumMembers(key).length
      )
    }
    case StyleUnit.point:
    case StyleUnit.percent:
      return kind !== 'number' && kind !== 'ordinal'
    case StyleUnit.auto:
      return kind === 'dimension' || kind === 'margin'
    default:
      return false
  }
}

const rgba = (value: readonly number[]) =>
  `rgba(${value[0]! * 255},${value[1]! * 255},${value[2]! * 255},${value[3]})`

function length(entry: Authored): string {
  if (entry.unit === StyleUnit.point) return `${entry.value}px`
  if (entry.unit === StyleUnit.percent) return `${entry.value}%`
  return 'auto'
}

// the css a node's authored record means: yoga's edge precedence (an edge,
// then its axis, then all) on the physical sides, then start and end as
// inline logical sides, which the cascade lets win as yoga lets them win.
// logical aliases fold in as react native's applyAliasedProps does.
function layoutCss(slot: Slot, css: Map<string, string>) {
  const get = (key: string) => slot.layout.get(FIELD[key]!)
  const put = (property: string, value: string) => css.set(property, value)
  const member = (key: string) => {
    const entry = get(key)
    const name = styleKeyOf(FIELD[key]!)
    return entry && name ? enumMembers(name)[entry.value] : undefined
  }

  for (const key of [
    'flexDirection',
    'alignItems',
    'alignContent',
    'justifyContent',
    'alignSelf',
    'flexWrap',
    'position',
    'boxSizing',
    'float',
    'clear',
  ]) {
    const value = member(key)
    if (value)
      put(
        key.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase()),
        value,
      )
  }
  const direction = member('direction')
  if (direction && direction !== 'inherit') put('direction', direction)
  const overflow = member('overflow')
  const overflowDefault = overflow === 'scroll' ? 'hidden' : overflow
  const overflowX = member('overflowX') ?? overflowDefault
  const overflowY = member('overflowY') ?? overflowDefault
  if (overflowX) put('overflow-x', overflowX)
  if (overflowY) put('overflow-y', overflowY)
  const display = member('display')
  if (display)
    put('display', display === 'flex' && slot.kind === NodeKind.text ? 'block' : display)
  const zIndex = slot.layout.get(Z_INDEX)
  if (zIndex) put('z-index', String(zIndex.value))

  const flex = get('flex')?.value
  const grow = get('flexGrow')?.value ?? (flex !== undefined && flex > 0 ? flex : 0)
  const shrink = get('flexShrink')?.value ?? (flex !== undefined && flex < 0 ? -flex : 0)
  const basisEntry = get('flexBasis')
  const basis =
    basisEntry && basisEntry.unit !== StyleUnit.auto
      ? length(basisEntry)
      : flex !== undefined && flex > 0
        ? '0px'
        : 'auto'
  put('flex', `${grow} ${shrink} ${basis}`)

  for (const [field, property] of DIMENSIONS) {
    const entry = slot.layout.get(field)
    if (entry) put(property, length(entry))
  }

  const sides = (
    property: (side: string) => string,
    keys: {
      all: string
      horizontal: string
      vertical: string
      top: string
      right: string
      bottom: string
      left: string
      start: string
      end: string
      inline?: string
      inlineStart: string
      inlineEnd: string
      block?: string
      blockStart: string
      blockEnd: string
    },
    fallback?: string,
  ) => {
    const all = get(keys.all)
    const horizontal = (keys.inline && get(keys.inline)) || get(keys.horizontal)
    const vertical = (keys.block && get(keys.block)) || get(keys.vertical)
    const top = get(keys.top) ?? get(keys.blockStart)
    const bottom = get(keys.bottom) ?? get(keys.blockEnd)
    const physical = {
      top: top ?? vertical ?? all,
      right: get(keys.right) ?? horizontal ?? all,
      bottom: bottom ?? vertical ?? all,
      left: get(keys.left) ?? horizontal ?? all,
    }
    for (const side of SIDES) {
      const entry = physical[side]
      if (entry) put(property(side), length(entry))
      else if (fallback) put(property(side), fallback)
    }
    const start = get(keys.inlineStart) ?? get(keys.start)
    const end = get(keys.inlineEnd) ?? get(keys.end)
    if (start) put(property('inline-start'), length(start))
    if (end) put(property('inline-end'), length(end))
  }
  const box = (prefix: string) => ({
    all: prefix,
    horizontal: prefix + 'Horizontal',
    vertical: prefix + 'Vertical',
    top: prefix + 'Top',
    right: prefix + 'Right',
    bottom: prefix + 'Bottom',
    left: prefix + 'Left',
    start: prefix + 'Start',
    end: prefix + 'End',
    inline: prefix + 'Inline',
    inlineStart: prefix + 'InlineStart',
    inlineEnd: prefix + 'InlineEnd',
    block: prefix + 'Block',
    blockStart: prefix + 'BlockStart',
    blockEnd: prefix + 'BlockEnd',
  })
  sides((side) => `padding-${side}`, box('padding'), '0')
  sides((side) => `margin-${side}`, box('margin'), '0')
  sides((side) => (side.startsWith('inline') ? `inset-${side}` : side), {
    all: 'inset',
    horizontal: 'insetInline',
    vertical: 'insetBlock',
    top: 'top',
    right: 'right',
    bottom: 'bottom',
    left: 'left',
    start: 'start',
    end: 'end',
    inlineStart: 'insetInlineStart',
    inlineEnd: 'insetInlineEnd',
    blockStart: 'insetBlockStart',
    blockEnd: 'insetBlockEnd',
  })

  const border = get('borderWidth')?.value
  for (const side of SIDES) {
    const width =
      get(`border${side[0]!.toUpperCase() + side.slice(1)}Width`)?.value ?? border
    put(`border-${side}-width`, `${width ?? 0}px`)
  }
  const gap = get('gap')
  const rowGap = get('rowGap') ?? gap
  const columnGap = get('columnGap') ?? gap
  if (rowGap) put('row-gap', length(rowGap))
  if (columnGap) put('column-gap', length(columnGap))
  const aspectRatio = get('aspectRatio')?.value
  if (aspectRatio !== undefined) put('aspect-ratio', String(aspectRatio))
}

class DomTxn implements PeachTxn {
  commands: Command[] = []
  payloads: Payload[] = []
  created: number[] = []
  createdRecognizers: number[] = []
  root: PeachNode = NODE_NONE

  constructor(
    private core: DomCore,
    readonly surface: PeachSurface,
  ) {}

  #resolve(node: PeachNode): number {
    const slot = this.core.resolve(node)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale handle')
    if (this.core.slots[slot]!.surface !== this.surface)
      fail(PeachStatus.invalid, 'node of another surface')
    return slot
  }
  #open() {
    if (this.core.surfaces.get(this.surface)?.txn !== this)
      fail(PeachStatus.invalid, 'transaction closed')
  }

  create(kind: NodeKind): PeachNode {
    this.#open()
    if (!Object.values(NodeKind).includes(kind)) fail(PeachStatus.invalid, 'unknown kind')
    const slot = this.core.allocate(kind, this.surface)
    this.created.push(slot)
    return this.core.handle(slot)
  }
  insert(parent: PeachNode, child: PeachNode, before: PeachNode): void {
    this.#open()
    this.#resolve(parent)
    this.#resolve(child)
    if (before !== NODE_NONE) this.#resolve(before)
    this.commands.push({ op: 'insert', node: child, parent, before })
  }
  remove(child: PeachNode): void {
    this.#open()
    this.#resolve(child)
    this.commands.push({ op: 'remove', node: child })
  }
  release(node: PeachNode): void {
    this.#open()
    this.#resolve(node)
    this.commands.push({ op: 'release', node })
  }
  setStyle(node: PeachNode, record: Uint8Array, replace = false): void {
    this.#open()
    this.#resolve(node)
    if (record.byteLength % STYLE_ENTRY_BYTES) fail(PeachStatus.schema, 'record length')
    const entries = readStyleRecord(record)
    if (!entries.every(validEntry)) fail(PeachStatus.schema, 'invalid style entry')
    this.payloads.push({ type: 'style', node, entries, replace })
  }
  setVector(node: PeachNode, record: Uint8Array): void {
    this.#open()
    const slot = this.#resolve(node)
    if (this.core.slots[slot]!.kind !== NodeKind.vector)
      fail(PeachStatus.invalid, 'not vector')
    validateVector(record)
    this.payloads.push({ type: 'vector', node, record: record.slice() })
  }
  setText(node: PeachNode, text: string): void {
    this.#open()
    const slot = this.#resolve(node)
    if (this.core.slots[slot]!.kind !== NodeKind.text)
      fail(PeachStatus.invalid, 'not text')
    if (!text.isWellFormed()) fail(PeachStatus.invalid, 'text is not unicode')
    this.payloads.push({ type: 'text', node, text })
  }
  setImage(node: PeachNode, resource: PeachResource): void {
    this.#open()
    const slot = this.#resolve(node)
    if (this.core.slots[slot]!.kind !== NodeKind.image)
      fail(PeachStatus.invalid, 'not image')
    if (resource && !this.core.resources.has(resource))
      fail(PeachStatus.invalid, 'unknown resource')
    this.payloads.push({ type: 'image', node, resource })
  }
  setScroll(node: PeachNode, props: ScrollProps): void {
    this.#open()
    const slot = this.#resolve(node)
    const known = ScrollFlag.nested * 2 - 1
    if (
      this.core.slots[slot]!.kind !== NodeKind.scroll ||
      props.flags & ~known ||
      props.alwaysBounce > 2 ||
      props.deceleration > 3 ||
      props.snapAlignment > 2 ||
      !Number.isFinite(props.decelerationRate) ||
      !Number.isFinite(props.snapInterval) ||
      props.snapInterval < 0 ||
      (props.adjustedInset &&
        !Object.values(props.adjustedInset).every(Number.isFinite)) ||
      !props.snapOffsets.every(Number.isFinite)
    )
      fail(PeachStatus.invalid, 'invalid scroll props')
    this.payloads.push({ type: 'scroll', node, flags: props.flags })
  }
  setList(): never {
    fail(PeachStatus.host, 'windowed lists require the list-v1 core extension')
  }
  bindList(): never {
    fail(PeachStatus.host, 'windowed lists require the list-v1 core extension')
  }
  setPolyline(node: PeachNode, line: PolylineProps | null): void {
    this.#open()
    const slot = this.#resolve(node)
    if (this.core.slots[slot]!.kind !== NodeKind.box)
      fail(PeachStatus.invalid, 'not a box')
    this.payloads.push({
      type: 'polyline',
      node,
      line: readPolylineRecord(polylineRecord(line)),
    })
  }
  setAccessibility(node: PeachNode, record: Uint8Array): void {
    this.#open()
    this.#resolve(node)
    this.payloads.push({
      type: 'accessibility',
      node,
      props: readAccessibilityRecord(record),
    })
  }
  setParagraph(node: PeachNode, props: ParagraphProps): void {
    this.#open()
    const slot = this.#resolve(node)
    if (
      this.core.slots[slot]!.kind !== NodeKind.text ||
      !Number.isInteger(props.numberOfLines) ||
      props.numberOfLines < 0 ||
      props.ellipsizeMode > Ellipsize.clip ||
      props.metrics > TextMetrics.android ||
      !(props.minimumFontScale >= 0 && props.minimumFontScale <= 1)
    )
      fail(PeachStatus.invalid, 'invalid paragraph props')
    this.payloads.push({ type: 'paragraph', node, lines: props.numberOfLines })
  }
  observe(node: PeachNode, bits: number): void {
    this.#open()
    // the browser delivers touches to the page itself on the light web
    if (bits & ~(Observe.frame | Observe.scroll))
      fail(PeachStatus.invalid, 'unknown observe bits')
    this.#resolve(node)
    this.payloads.push({ type: 'observe', node, bits })
  }
  #desc(desc: RecognizerDesc): RecognizerChange {
    const config = readArenaConfig(desc)
    const relation = (list: readonly PeachRecognizer[] = []) => {
      for (const handle of list)
        if (this.core.resolveRecognizer(handle) < 0)
          fail(PeachStatus.staleHandle, 'stale recognizer')
      return [...list]
    }
    const groups = (desc.groups ?? []).map((group) => {
      if (!Object.values(CompositionKind).includes(group.kind) || !group.members.length)
        fail(PeachStatus.invalid, 'invalid gesture group')
      const seen = new Set<PeachRecognizer>()
      return {
        kind: group.kind,
        members: group.members.map((branch) => {
          if (!branch.length) fail(PeachStatus.invalid, 'empty gesture branch')
          for (const handle of branch) {
            if (seen.has(handle))
              fail(PeachStatus.invalid, 'duplicate gesture group member')
            seen.add(handle)
          }
          return relation(branch)
        }),
      }
    })
    return {
      config,
      groups,
      relations: [
        relation(desc.requireToFail),
        relation(desc.simultaneousWith),
        relation(desc.blocks),
      ],
    }
  }
  #recognizer(recognizer: PeachRecognizer): number {
    const index = this.core.resolveRecognizer(recognizer)
    if (index < 0) fail(PeachStatus.staleHandle, 'stale recognizer')
    if (this.core.slots[this.core.recognizers[index]!.slot]!.surface !== this.surface)
      fail(PeachStatus.invalid, 'recognizer of another surface')
    return index
  }
  addRecognizer(node: PeachNode, desc: RecognizerDesc): PeachRecognizer {
    this.#open()
    const slot = this.#resolve(node)
    const change = this.#desc(desc)
    const index = this.core.allocateRecognizer(slot)
    this.createdRecognizers.push(index)
    this.payloads.push({ type: 'recognizer', node, index, op: 'add', change })
    return this.core.recognizerHandle(index)
  }
  setRecognizer(recognizer: PeachRecognizer, desc: RecognizerDesc): void {
    this.#open()
    const index = this.#recognizer(recognizer)
    const change = this.#desc(desc)
    const node = this.core.handle(this.core.recognizers[index]!.slot)
    this.payloads.push({ type: 'recognizer', node, index, op: 'set', change })
  }
  removeRecognizer(recognizer: PeachRecognizer): void {
    this.#open()
    const index = this.#recognizer(recognizer)
    const node = this.core.handle(this.core.recognizers[index]!.slot)
    this.payloads.push({ type: 'recognizer', node, index, op: 'remove' })
  }
  commit(): void {
    this.#open()
    this.core.commit(this)
  }
  abandon(): void {
    if (this.core.surfaces.get(this.surface)?.txn !== this) return
    for (const slot of this.created)
      if (this.core.slots[slot]!.state === 'speculative') this.core.retire(slot)
    for (const index of this.createdRecognizers) this.core.freeRecognizer(index)
    this.core.surfaces.get(this.surface)!.txn = null
  }
}

// the content box inside the border box
function contentBox(element: Element): PeachRect {
  const style = getComputedStyle(element)
  const edge = (side: string) =>
    parseFloat(style.getPropertyValue(`padding-${side}`)) +
    parseFloat(style.getPropertyValue(`border-${side}-width`))
  const rect = element.getBoundingClientRect()
  const left = edge('left')
  const top = edge('top')
  return {
    x: left,
    y: top,
    width: Math.max(0, rect.width - left - edge('right')),
    height: Math.max(0, rect.height - top - edge('bottom')),
  }
}

type MotionRunner = { validKernel: typeof validKernel; runKernel: typeof runKernel }

class DomCore implements PeachCore, PeachHtmlGeometry {
  readonly abiVersion = 2
  slots: Slot[] = []
  free: number[] = []
  surfaces = new Map<PeachSurface, Surface>()
  recognizers: Recognizer[] = []
  freeRecognizers: number[] = []
  resources = new Map<PeachResource, Resource>()
  resourceOf = new Map<string, PeachResource>()
  events: PeachEvent[] = []
  nextSurface = 1
  nextResource = 1
  nextTag = 1
  elements = new WeakMap<Element, number>()
  family = ''

  private pointerStyle: HTMLStyleElement
  private nested: NestedScrollArena
  private nextCss = new Map<string, string>()

  constructor(
    private host: HTMLElement,
    private schema: number,
    private gestures: Awaited<ReturnType<typeof createGestureModule>>,
    private kernelRunner?: MotionRunner,
  ) {
    this.nested = new NestedScrollArena(
      gestures,
      (node) => {
        const slot = this.resolve(node)
        const parent = slot < 0 ? -1 : this.slots[slot]!.parent
        return parent < 0 ? NODE_NONE : this.handle(parent)
      },
      (node) => {
        const slot = this.resolve(node)
        const rect = slot < 0 ? null : this.slots[slot]!.element?.getBoundingClientRect()
        return { x: rect?.left ?? 0, y: rect?.top ?? 0 }
      },
    )
    this.pointerStyle = host.ownerDocument.createElement('style')
    this.pointerStyle.textContent =
      '[data-peach-pointer="none"],[data-peach-pointer="none"] *,' +
      '[data-peach-pointer="box-only"]:not([data-peach-contents]) *{pointer-events:none!important}'
    host.append(this.pointerStyle)
  }

  extension(name: string): number {
    return Number(name === 'paint-v1' || name === 'vector-v1')
  }
  styleSchema(): number {
    return this.schema
  }

  querySelector(node: PeachNode, query: SelectorQuery, selector: string): PeachNode[] {
    const element = this.slots[this.resolve(node)]?.element
    if (!element) return []
    const handles = (matches: Iterable<Element>) =>
      Array.from(matches).flatMap((match) => {
        const slot = this.elements.get(match)
        return slot === undefined ? [] : [this.handle(slot)]
      })
    switch (query) {
      case SelectorQuery.matches:
        return element.matches(selector) ? [node] : []
      case SelectorQuery.closest: {
        const match = element.closest(selector)
        return match ? handles([match]) : []
      }
      case SelectorQuery.first: {
        const match = element.querySelector(selector)
        return match ? handles([match]) : []
      }
      case SelectorQuery.all:
        return handles(element.querySelectorAll(selector))
    }
  }

  resolve(node: PeachNode): number {
    const slot = handleLow(node)
    const entry = this.slots[slot]
    return entry && entry.state !== 'free' && entry.generation === handleHigh(node)
      ? slot
      : -1
  }
  handle(slot: number): PeachNode {
    return handleOf(slot, this.slots[slot]!.generation)
  }
  resolveRecognizer(recognizer: PeachRecognizer): number {
    const index = handleLow(recognizer)
    const entry = this.recognizers[index]
    return entry && entry.state !== 'free' && entry.generation === handleHigh(recognizer)
      ? index
      : -1
  }
  recognizerHandle(index: number): PeachRecognizer {
    return handleOf(index, this.recognizers[index]!.generation)
  }
  allocateRecognizer(slot: number): number {
    let index = this.freeRecognizers.pop()
    if (index === undefined) {
      index = this.recognizers.length
      this.recognizers.push({
        generation: 1,
        state: 'free',
        slot: -1,
        tag: 0,
        enabled: false,
      })
    }
    Object.assign(this.recognizers[index]!, { state: 'speculative', slot })
    return index
  }
  freeRecognizer(index: number) {
    const entry = this.recognizers[index]!
    if (entry.state === 'free') return
    if (entry.state === 'live')
      this.surfaces.get(this.slots[entry.slot]!.surface)?.arena.remove(entry.tag)
    const generation = entry.generation + 1
    this.recognizers[index] = {
      generation: generation < HANDLE_GENERATIONS ? generation : 0,
      state: 'free',
      slot: -1,
      tag: 0,
      enabled: false,
    }
    if (generation < HANDLE_GENERATIONS) this.freeRecognizers.push(index)
  }
  allocate(kind: NodeKind, surface: PeachSurface): number {
    let slot = this.free.pop()
    if (slot === undefined) {
      slot = this.slots.length
      this.slots.push(this.#empty(1))
    }
    Object.assign(this.slots[slot]!, { state: 'speculative', kind, surface })
    return slot
  }
  #empty(generation: number): Slot {
    return {
      generation,
      state: 'free',
      kind: NodeKind.box,
      surface: 0,
      parent: -1,
      children: [],
      element: null,
      paint: null,
      css: null,
      tintLayer: null,
      layout: new Map(),
      fill: '',
      color: 'rgba(0,0,0,1)',
      fontSize: 14,
      text: '',
      lines: 0,
      observe: 0,
      image: 0,
      resize: 0,
      tint: '',
      scroll: 0,
      previous: null,
      motion: null,
      translateY: 0,
    }
  }
  retire(slot: number) {
    this.nested.retire(this.handle(slot))
    this.recognizers.forEach((recognizer, index) => {
      if (recognizer.slot === slot) this.freeRecognizer(index)
    })
    const entry = this.slots[slot]!
    entry.element?.remove()
    if (entry.image) this.#use(entry.image, -1)
    const generation = entry.generation + 1
    this.slots[slot] = this.#empty(generation < HANDLE_GENERATIONS ? generation : 0)
    if (generation < HANDLE_GENERATIONS) this.free.push(slot)
  }
  #adopt(slot: number) {
    const entry = this.slots[slot]!
    entry.state = 'live'
    const element = document.createElement('div')
    this.elements.set(element, slot)
    entry.element = element
    entry.css = new Map()
    this.#paint(entry, false)
  }
  #surface(surface: PeachSurface): Surface {
    const value = this.surfaces.get(surface)
    if (!value) fail(PeachStatus.invalid, 'unknown surface')
    return value
  }

  createSurface(device: PeachDevice): PeachSurface {
    validateDevice(device)
    const id = this.nextSurface++
    const element = document.createElement('div')
    element.style.cssText = 'position:relative;overflow:hidden'
    element.style.fontFamily = this.family ? JSON.stringify(this.family) : 'system-ui'
    this.host.append(element)
    const surface: Surface = {
      id,
      element,
      container: -1,
      root: NODE_NONE,
      txn: null,
      device,
      arena: new GestureArena(
        this.gestures,
        (tag) => {
          const recognizer = this.recognizers.find(
            (entry) => entry.state === 'live' && entry.tag === tag,
          )
          if (!recognizer) return null
          return {
            ...this.#rect(surface, recognizer.slot),
            scroll: this.slots[recognizer.slot]!.kind === NodeKind.scroll,
          }
        },
        (event) => {
          const index = this.recognizers.findIndex(
            (entry) => entry.state === 'live' && entry.tag === event.tag,
          )
          if (index < 0) return
          this.events.push({
            type: EventType.gesture,
            surface: id,
            node: this.handle(this.recognizers[index]!.slot),
            timeMs: event.time,
            recognizer: this.recognizerHandle(index),
            state: event.state,
            oldState: event.old,
            pointers: event.pointers,
            pointerInside: event.pointerInside,
            source: event.wheel ? 'wheel' : 'touch',
            x: event.x,
            y: event.y,
            surfaceX: event.absX,
            surfaceY: event.absY,
            translationX: event.translationX,
            translationY: event.translationY,
            velocityX: event.velocityX,
            velocityY: event.velocityY,
            durationMs: event.duration,
            scale: event.scale,
            rotation: event.rotation,
            focalX: event.focalX,
            focalY: event.focalY,
          })
        },
        (tag) => {
          const recognizer = this.recognizers.find(
            (entry) => entry.state === 'live' && entry.tag === tag,
          )
          return recognizer ? this.#scrollAxes(recognizer.slot) : 0
        },
      ),
      contacts: new Map(),
    }
    this.surfaces.set(id, surface)
    const container = this.allocate(NodeKind.box, id)
    this.#adopt(container)
    surface.container = container
    element.append(this.slots[container]!.element!)
    for (const [type, phase] of [
      ['pointerdown', ArenaPhase.down],
      ['pointermove', ArenaPhase.move],
      ['pointerup', ArenaPhase.up],
      ['pointercancel', ArenaPhase.cancel],
    ] as const)
      element.addEventListener(type, (event) => this.#pointer(surface, phase, event))
    element.addEventListener('pointerleave', (event) => {
      if (event.pointerType !== 'mouse' && event.pointerType !== 'pen') return
      const origin = element.getBoundingClientRect()
      surface.arena.hover(
        event.pointerId,
        [],
        event.clientX - origin.left,
        event.clientY - origin.top,
        event.timeStamp,
      )
    })
    element.addEventListener('scroll', (event) => this.#scrolled(id, event), {
      capture: true,
      passive: true,
    })
    this.setDevice(id, device)
    return id
  }
  setDevice(surface: PeachSurface, device: PeachDevice): void {
    const value = this.#surface(surface)
    validateDevice(device)
    if (value.txn) fail(PeachStatus.state, 'transaction open')
    value.device = device
    value.element.style.width = `${device.width}px`
    value.element.style.height = `${device.height}px`
    const container = this.slots[value.container]!
    container.layout.set(FIELD.width!, { unit: StyleUnit.point, value: device.width })
    container.layout.set(FIELD.height!, { unit: StyleUnit.point, value: device.height })
    this.#paint(container, false)
    this.#frames(value, performance.now())
  }
  setRoot(surface: PeachSurface, root: PeachNode): void {
    const value = this.#surface(surface)
    const slot = this.resolve(root)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale root')
    if (slot === value.container) fail(PeachStatus.invalid, 'surface box')
    const parent = this.slots[slot]!.parent
    if (parent >= 0 && parent !== value.container)
      fail(PeachStatus.state, 'root has a parent')
    const own = !value.txn
    const txn = value.txn ?? this.begin(surface)
    if (!(txn instanceof DomTxn)) fail(PeachStatus.state, 'foreign transaction')
    const previous = txn.root || value.root
    try {
      if (previous && previous !== root && this.resolve(previous) >= 0)
        txn.remove(previous)
      txn.insert(this.handle(value.container), root, NODE_NONE)
      txn.root = root
      if (own) txn.commit()
    } catch (error) {
      if (own) txn.abandon()
      throw error
    }
  }
  destroySurface(surface: PeachSurface): void {
    const value = this.surfaces.get(surface)
    if (!value) return
    value.txn?.abandon()
    this.slots.forEach((slot, index) => {
      if (slot.state !== 'free' && slot.surface === surface) this.retire(index)
    })
    value.element.remove()
    value.arena.destroy()
    this.surfaces.delete(surface)
    this.events = this.events.filter((event) => event.surface !== surface)
  }
  begin(surface: PeachSurface): PeachTxn {
    const value = this.#surface(surface)
    if (value.txn) fail(PeachStatus.state, 'transaction open')
    value.txn = new DomTxn(this, surface)
    return value.txn
  }

  commit(txn: DomTxn) {
    const surface = this.#surface(txn.surface)
    const staged = new Map<number, Stage>()
    const stage = (slot: number): Stage => {
      let value = staged.get(slot)
      if (!value) {
        const entry = this.slots[slot]!
        value = {
          parent: entry.parent,
          children: [...entry.children],
          live: entry.state !== 'free',
          changed: false,
        }
        staged.set(slot, value)
      }
      return value
    }
    const liveAfter = (slot: number) =>
      staged.get(slot)?.live ?? this.slots[slot]!.state !== 'free'
    const detach = (slot: number) => {
      const node = stage(slot)
      if (node.parent >= 0) {
        const parent = stage(node.parent)
        const index = parent.children.indexOf(slot)
        if (index >= 0) parent.children.splice(index, 1)
        parent.changed = true
      }
      node.parent = -1
    }
    for (const command of txn.commands) {
      const slot = this.resolve(command.node)
      if (slot < 0 || !liveAfter(slot))
        fail(PeachStatus.staleHandle, 'stale node in commit')
      const node = stage(slot)
      if (command.op === 'release') {
        for (const child of node.children) stage(child).parent = -1
        node.children = []
        detach(slot)
        node.live = false
        continue
      }
      if (command.op === 'remove') {
        detach(slot)
        continue
      }
      const target = this.resolve(command.parent)
      const before = command.before ? this.resolve(command.before) : -1
      const kind = target >= 0 ? this.slots[target]!.kind : NodeKind.box
      if (
        target < 0 ||
        !liveAfter(target) ||
        kind === NodeKind.text ||
        kind === NodeKind.image ||
        kind === NodeKind.leaf ||
        kind === NodeKind.vector
      )
        fail(PeachStatus.state, 'parent cannot take children')
      if (
        command.before &&
        (before < 0 ||
          before === slot ||
          !liveAfter(before) ||
          stage(before).parent !== target)
      )
        fail(PeachStatus.state, 'before is not a child of parent')
      for (let ancestor = target; ancestor >= 0; ancestor = stage(ancestor).parent)
        if (ancestor === slot) fail(PeachStatus.state, 'insert makes a cycle')
      detach(slot)
      const parent = stage(target)
      const index = before >= 0 ? parent.children.indexOf(before) : parent.children.length
      parent.children.splice(index, 0, slot)
      node.parent = target
      parent.changed = true
    }
    const root = surface.container
    if (!liveAfter(root) || stage(root).parent >= 0)
      fail(PeachStatus.state, 'surface box moved')
    for (const slot of txn.created) {
      if (!liveAfter(slot)) continue
      let top = slot
      while (stage(top).parent >= 0) top = stage(top).parent
      if (top !== root && this.slots[top]!.state === 'speculative')
        stage(slot).live = false
    }
    for (const node of staged.values())
      if (node.live && node.parent >= 0 && !liveAfter(node.parent))
        fail(PeachStatus.state, 'live node under a released parent')

    // validated: publish
    for (const slot of txn.created) if (liveAfter(slot)) this.#adopt(slot)
    for (const [slot, node] of staged) {
      if (!node.live) continue
      const entry = this.slots[slot]!
      entry.parent = node.parent
      entry.children = node.children
    }
    for (const [slot, node] of staged) {
      if (!node.changed || !node.live) continue
      const element = this.slots[slot]!.element!
      const children = new Set<Element>(
        node.children.map((child) => this.slots[child]!.element!),
      )
      const paint = this.slots[slot]!.paint
      if (paint) children.add(paint)
      for (const child of [...element.children]) if (!children.has(child)) child.remove()
    }
    for (const [slot, node] of staged) {
      if (!node.changed || !node.live) continue
      const element = this.slots[slot]!.element!
      node.children.forEach((child, index) => {
        const childElement = this.slots[child]!.element!
        const position = index + Number(!!this.slots[slot]!.paint)
        if (element.children[position] !== childElement)
          element.insertBefore(childElement, element.children[position] ?? null)
      })
    }
    for (const [slot, node] of staged) {
      if (node.live) {
        if (node.parent < 0 && slot !== root) this.slots[slot]!.element?.remove()
        continue
      }
      if (this.slots[slot]!.state !== 'free') this.retire(slot)
    }
    const created = new Set(txn.created)
    const dirty = new Set<number>()
    const dimensions: Extract<Payload, { type: 'style' }>[] = []
    let text: Set<number> | undefined
    for (const payload of txn.payloads) {
      const slot = this.resolve(payload.node)
      if (slot < 0 || this.slots[slot]!.state !== 'live') continue
      if (payload.type === 'style' && payload.replace) {
        const entry = this.slots[slot]!
        const next = new Map(payload.entries.map((style) => [style.field, style]))
        payload.entries = []
        for (const [field, style] of next) {
          const previous = entry.authored?.get(field)
          if (
            previous?.unit !== style.unit ||
            style.value.some((value, index) => value !== previous.value[index])
          )
            payload.entries.push(style)
        }
        if (entry.authored)
          for (const field of entry.authored.keys())
            if (!next.has(field))
              payload.entries.push({ field, unit: StyleUnit.unset, value: [0, 0, 0, 0] })
        entry.authored = next
        if (!payload.entries.length) continue
      }
      this.#apply(slot, payload, created.has(slot))
      if (
        payload.type === 'style' &&
        payload.entries.every(({ field }) => DIMENSIONS.has(field))
      )
        dimensions.push(payload)
      else if (payload.type === 'text') (text ??= new Set()).add(slot)
      else if (
        payload.type === 'style' ||
        payload.type === 'scroll' ||
        payload.type === 'paragraph' ||
        payload.type === 'image' ||
        payload.type === 'recognizer'
      )
        dirty.add(slot)
    }
    // a committed add or set takes its relations as the tags of the
    // recognizers they name; one released meanwhile drops out
    for (const payload of txn.payloads) {
      if (payload.type !== 'recognizer' || payload.op === 'remove') continue
      const recognizer = this.recognizers[payload.index]!
      if (recognizer.state !== 'live' || this.resolve(payload.node) < 0) continue
      const tags = (handles: readonly PeachRecognizer[]) =>
        handles.flatMap((handle) => {
          const other = this.recognizers[this.resolveRecognizer(handle)]
          return other?.state === 'live' ? [other.tag] : []
        })
      const [requireToFail, simultaneousWith, blocks] = payload.change.relations
      recognizer.enabled = payload.change.config.enabled
      surface.arena.update(recognizer.tag, {
        ...payload.change.config,
        requireToFail: tags(requireToFail),
        simultaneousWith: tags(simultaneousWith),
        blocks: tags(blocks),
        groups: payload.change.groups.map((group) => ({
          kind: group.kind,
          members: group.members.map(tags),
        })),
      })
    }
    for (const index of txn.createdRecognizers)
      if (this.recognizers[index]!.state === 'speculative') this.freeRecognizer(index)
    for (const slot of dirty) {
      const entry = this.slots[slot]!
      // as gesture handler's web delegate does for a view with an enabled
      // handler: the browser neither selects, scrolls nor zooms from it, so a
      // drag reaches the recognizers instead of becoming a selection, a
      // browser pan or a drag and drop that cancels the pointer
      const handled = this.recognizers.some(
        (recognizer) =>
          recognizer.state === 'live' && recognizer.slot === slot && recognizer.enabled,
      )
      this.#paint(entry, handled)
    }
    for (const payload of dimensions) {
      const slot = this.resolve(payload.node)
      if (dirty.has(slot)) continue
      const entry = this.slots[slot]!
      for (const { field } of payload.entries) {
        const property = DIMENSIONS.get(field)!
        const value = entry.layout.get(field)
        this.#setCss(
          entry,
          property,
          value
            ? length(value)
            : Object.hasOwn(BOX, property)
              ? BOX[property]
              : undefined,
        )
      }
    }
    if (text)
      for (const slot of text) {
        const entry = this.slots[slot]!
        if (entry.element!.textContent !== entry.text)
          entry.element!.textContent = entry.text
      }
    if (txn.root) surface.root = txn.root
    surface.txn = null
    this.#frames(surface, performance.now())
  }

  #paint(entry: Slot, handled: boolean) {
    const element = entry.element!
    const next = this.nextCss
    for (const [property, value] of BOX_ENTRIES) next.set(property, value)
    if (entry.kind === NodeKind.text) {
      next.set('display', 'block')
      next.set('white-space', 'pre-wrap')
      next.set('overflow-wrap', 'break-word')
      next.set('color', entry.color)
      next.set('font-size', `${entry.fontSize}px`)
    }
    layoutCss(entry, next)
    if (entry.kind === NodeKind.text && entry.lines) {
      next.set('display', '-webkit-box')
      next.set('-webkit-box-orient', 'vertical')
      next.set('-webkit-line-clamp', String(entry.lines))
      next.set('overflow-x', 'hidden')
      next.set('overflow-y', 'hidden')
    }
    if (entry.kind === NodeKind.scroll) {
      const along = entry.scroll & ScrollFlag.disabled ? 'hidden' : 'auto'
      const horizontal = entry.scroll & ScrollFlag.horizontal
      next.set('overflow-x', horizontal ? along : 'hidden')
      next.set('overflow-y', horizontal ? 'hidden' : along)
      if (entry.scroll & ScrollFlag.noBounce) next.set('overscroll-behavior', 'none')
    }
    const image = this.resources.get(entry.image)
    const url = image && `url(${JSON.stringify(image.url)})`
    if (entry.fill) next.set('background-color', entry.fill)
    if (url && !entry.tint) {
      const { position, size, repeat } = PLACEMENT[entry.resize]!
      next.set('background-image', url)
      next.set('background-position', position)
      next.set('background-size', size)
      next.set('background-repeat', repeat)
    }
    if (entry.kind === NodeKind.image) {
      if (url && entry.tint) {
        if (!entry.tintLayer) {
          const layer = element.ownerDocument.createElement('div')
          layer.style.position = 'absolute'
          layer.style.inset = '0'
          entry.tintLayer = { element: layer, mask: '', color: '' }
        }
        const tint = entry.tintLayer
        if (tint.element.parentNode !== element) element.append(tint.element)
        const { position, size, repeat } = PLACEMENT[entry.resize]!
        const mask = `${url} ${position} / ${size} ${repeat}`
        if (tint.mask !== mask) {
          tint.element.style.mask = mask
          tint.mask = mask
        }
        if (tint.color !== entry.tint) {
          tint.element.style.backgroundColor = entry.tint
          tint.color = entry.tint
        }
      } else entry.tintLayer?.element.remove()
    }
    if (entry.motion) next.set('transform', `translateY(${entry.translateY}px)`)
    if (handled) {
      next.set('user-select', 'none')
      next.set('-webkit-user-select', 'none')
      next.set('touch-action', 'none')
      next.set('-webkit-touch-callout', 'none')
    }
    const pointer =
      enumMembers('pointerEvents')[entry.layout.get(POINTER_EVENTS)?.value ?? 0]!
    if (element.dataset.peachPointer !== pointer) element.dataset.peachPointer = pointer
    element.toggleAttribute(
      'data-peach-contents',
      entry.layout.get(FIELD.display!)?.value ===
        enumMembers('display').indexOf('contents'),
    )
    next.set(
      'pointer-events',
      pointer === 'none' || pointer === 'box-none' ? 'none' : 'auto',
    )
    const region = entry.layout.get(APP_REGION)?.value
    if (region) next.set('app-region', enumMembers('appRegion')[region]!)

    const previous = entry.css!
    const style = element.style
    for (const property of previous.keys()) {
      if (next.has(property)) continue
      this.#setCss(entry, property, undefined)
    }
    let reorderInset = false,
      reorderMargin = false,
      reorderPadding = false
    for (const [property, value] of next) {
      if (previous.get(property) === value) continue
      reorderInset ||= SIDES.some((side) => side === property)
      reorderMargin ||= /^margin-(?:left|right)$/.test(property)
      reorderPadding ||= /^padding-(?:left|right)$/.test(property)
      this.#setCss(entry, property, value)
    }
    // logical edges follow physical ones even when a physical side changes later
    for (const prefix of reorderInset || reorderMargin || reorderPadding
      ? ['inset', 'margin', 'padding']
      : []) {
      if (
        !(prefix === 'inset'
          ? reorderInset
          : prefix === 'margin'
            ? reorderMargin
            : reorderPadding)
      )
        continue
      for (const edge of ['start', 'end']) {
        const property = `${prefix}-inline-${edge}`
        const value = next.get(property)
        if (value === undefined) continue
        style.removeProperty(property)
        style.setProperty(property, value)
      }
    }
    next.clear()
  }

  #setCss(entry: Slot, property: string, value: string | undefined) {
    const css = entry.css!
    if (css.get(property) === value) return
    const style = entry.element!.style
    if (value === undefined) {
      style.removeProperty(property)
      css.delete(property)
      return
    }
    if (CSS.supports(property, value)) style.setProperty(property, value)
    else {
      style.removeProperty(property)
      if (Object.hasOwn(BOX, property))
        style.setProperty(
          property,
          entry.kind === NodeKind.text && property === 'display'
            ? 'block'
            : BOX[property]!,
        )
    }
    css.set(property, value)
  }

  #apply(slot: number, payload: Payload, created: boolean) {
    const entry = this.slots[slot]!
    switch (payload.type) {
      case 'style':
        for (const { field, unit, value } of payload.entries) {
          if (field === CSS_LAYOUT) continue
          if (
            LAYOUT.has(field) ||
            field === POINTER_EVENTS ||
            field === APP_REGION ||
            field === Z_INDEX
          ) {
            if (unit === StyleUnit.unset) entry.layout.delete(field)
            else entry.layout.set(field, { unit, value: value[0]! })
          } else if (field === FONT_SIZE)
            entry.fontSize = unit === StyleUnit.unset ? 14 : value[0]!
          else if (field === RESIZE) entry.resize = value[0]!
          else if (field === COLOR)
            entry.color = unit === StyleUnit.unset ? 'rgba(0,0,0,1)' : rgba(value)
          else if (field === TINT)
            entry.tint = unit === StyleUnit.unset ? '' : rgba(value)
          else entry.fill = unit === StyleUnit.unset ? '' : rgba(value)
        }
        break
      case 'text':
        entry.text = payload.text
        break
      case 'accessibility': {
        const element = entry.element!
        for (const [key, value] of Object.entries(accessibilityAttributes(payload.props)))
          if (value === undefined) element.removeAttribute(key)
          else element.setAttribute(key, value)
        break
      }
      case 'scroll':
        entry.scroll = payload.flags
        break
      case 'paragraph':
        entry.lines = payload.lines
        break
      case 'vector':
        entry.paint?.remove()
        entry.paint = payload.record.length ? vectorSvg(payload.record) : null
        if (entry.paint) entry.element!.prepend(entry.paint)
        break
      case 'polyline':
        entry.paint?.remove()
        entry.paint = payload.line ? polylineSvg(payload.line) : null
        if (entry.paint) entry.element!.prepend(entry.paint)
        break
      case 'recognizer': {
        const recognizer = this.recognizers[payload.index]!
        if (payload.op === 'remove') this.freeRecognizer(payload.index)
        else if (payload.op === 'add') {
          recognizer.state = 'live'
          recognizer.tag = this.nextTag++
          this.surfaces
            .get(entry.surface)!
            .arena.add(recognizer.tag, payload.change.config)
        }
        break
      }
      case 'observe':
        // a node starts its frame history at commit, as the core's lanes do
        if (payload.bits & Observe.frame && !(entry.observe & Observe.frame))
          entry.previous = created
            ? { x: 0, y: 0, width: 0, height: 0 }
            : this.#measure(slot)
        entry.observe = payload.bits
        break
      case 'image':
        if (payload.resource === entry.image) break
        if (entry.image) this.#use(entry.image, -1)
        entry.image = payload.resource
        if (payload.resource) {
          this.#use(payload.resource, 1)
          this.#load(slot, payload.resource)
        }
        break
    }
  }

  #load(slot: number, resource: PeachResource) {
    const { url } = this.resources.get(resource)!
    const node = this.handle(slot)
    const entry = this.slots[slot]!
    const image = new Image()
    this.resources.get(resource)!.image = image
    const report = (
      type: typeof EventType.resourceLoaded | typeof EventType.resourceFailed,
    ) => {
      if (this.resolve(node) !== slot || this.slots[slot]!.image !== resource) return
      this.events.push({
        type,
        surface: entry.surface,
        node,
        timeMs: performance.now(),
        resource,
        width: image.naturalWidth,
        height: image.naturalHeight,
      })
    }
    image.onload = () => report(EventType.resourceLoaded)
    image.onerror = () => report(EventType.resourceFailed)
    image.src = url
  }

  #use(resource: PeachResource, delta: number) {
    const value = this.resources.get(resource)
    if (!value) return
    value.users += delta
    if (!value.refs && !value.users) {
      this.resources.delete(resource)
      this.resourceOf.delete(value.url)
    }
  }

  resourceCreate(url: string): PeachResource {
    if (!url) fail(PeachStatus.invalid, 'empty url')
    const existing = this.resourceOf.get(url)
    if (existing) {
      this.resources.get(existing)!.refs++
      return existing
    }
    const id = this.nextResource++
    this.resources.set(id, { url, refs: 1, users: 0 })
    this.resourceOf.set(url, id)
    return id
  }
  resourceRelease(resource: PeachResource): void {
    const value = this.resources.get(resource)
    if (!value || !value.refs) return
    value.refs--
    this.#use(resource, 0)
  }

  resourceRead(resource: PeachResource): PeachResourceInfo {
    const value = this.resources.get(resource)
    if (!value) fail(PeachStatus.staleHandle, 'stale handle')
    const image = value.image
    const state = !image
      ? ResourceState.idle
      : !image.complete
        ? ResourceState.loading
        : image.naturalWidth
          ? ResourceState.loaded
          : ResourceState.failed
    const loaded = state === ResourceState.loaded
    return {
      state,
      width: loaded ? image!.naturalWidth : 0,
      height: loaded ? image!.naturalHeight : 0,
    }
  }

  // a node's layout frame: its border box from its parent's, before the
  // parent's scroll and its own motion
  #measure(slot: number): PeachRect {
    const entry = this.slots[slot]!
    const element = entry.element!
    const rect = element.getBoundingClientRect()
    const parent = entry.parent >= 0 ? this.slots[entry.parent]!.element! : null
    if (!parent) return { x: 0, y: 0, width: rect.width, height: rect.height }
    const origin = parent.getBoundingClientRect()
    return {
      x: rect.left - origin.left + parent.scrollLeft,
      y: rect.top - origin.top + parent.scrollTop - entry.translateY,
      width: rect.width,
      height: rect.height,
    }
  }

  #frames(surface: Surface, timeMs: number) {
    this.slots.forEach((entry, slot) => {
      if (entry.state !== 'live' || !(entry.observe & Observe.frame)) return
      if (entry.surface !== surface.id) return
      const rect = this.#measure(slot)
      const previous = entry.previous
      entry.previous = rect
      if (
        previous &&
        previous.x === rect.x &&
        previous.y === rect.y &&
        previous.width === rect.width &&
        previous.height === rect.height
      )
        return
      this.events.push({
        type: EventType.frameChanged,
        surface: entry.surface,
        node: this.handle(slot),
        timeMs,
        frame: { x: rect.x, y: rect.y, width: rect.width, height: rect.height },
      })
    })
  }

  // a node's box on the surface, as the core's arena reads it
  #rect(surface: Surface, slot: number) {
    const rect = this.slots[slot]!.element!.getBoundingClientRect()
    const origin = surface.element.getBoundingClientRect()
    return {
      left: rect.left - origin.left,
      top: rect.top - origin.top,
      width: rect.width,
      height: rect.height,
    }
  }
  // the core input arena's scroll_axes: the scroll containers at or under a
  // slot that consume a drag along their axis, a bouncing one always, else
  // one whose content overflows it
  #scrollAxes(slot: number): number {
    const { kind, scroll, element, children } = this.slots[slot]!
    let axes = 0
    if (kind === NodeKind.scroll && !(scroll & ScrollFlag.disabled)) {
      const horizontal = scroll & ScrollFlag.horizontal
      const overflow = horizontal
        ? element!.scrollWidth - element!.clientWidth
        : element!.scrollHeight - element!.clientHeight
      if (!(scroll & ScrollFlag.noBounce) || overflow > 0.5) axes |= horizontal ? 2 : 1
    }
    for (const child of children) axes |= this.#scrollAxes(child)
    return axes
  }
  // each pointer with its path fixed at its down and every pointer down after
  // the change, as the core's input arena feeds its recognizers
  #pointer(surface: Surface, phase: ArenaPhase, event: PointerEvent) {
    const { contacts } = surface
    const id = event.pointerId
    const origin = surface.element.getBoundingClientRect()
    const x = event.clientX - origin.left
    const y = event.clientY - origin.top
    let contact = contacts.get(id)
    const path = () => {
      const tags: number[] = []
      for (
        let element = event.target instanceof Element ? event.target : null;
        element && element !== surface.element;
        element = element.parentElement
      ) {
        const slot = this.elements.get(element)
        tags.push(
          ...this.recognizers
            .filter((entry) => entry.state === 'live' && entry.slot === slot)
            .map((entry) => entry.tag)
            .sort((a, b) => a - b),
        )
      }
      return tags
    }
    if (phase === ArenaPhase.down) {
      if (contact) return
      surface.element.setPointerCapture(id)
      contacts.set(id, (contact = { id, x, y, path: path() }))
    } else if (!contact) {
      // a mouse or pen moving with nothing pressed is the hover stream
      if (
        phase === ArenaPhase.move &&
        (event.pointerType === 'mouse' || event.pointerType === 'pen')
      )
        surface.arena.hover(id, path(), x, y, event.timeStamp)
      return
    }
    contact.x = x
    contact.y = y
    if (phase === ArenaPhase.up || phase === ArenaPhase.cancel) contacts.delete(id)
    surface.arena.pointer(
      contact.path,
      phase,
      contact,
      [...contacts.values()],
      event.timeStamp,
    )
  }
  #scrolled(id: PeachSurface, event: Event) {
    const slot =
      event.target instanceof Element ? this.elements.get(event.target) : undefined
    if (slot === undefined || this.slots[slot]!.kind !== NodeKind.scroll) return
    if (!(this.slots[slot]!.observe & Observe.scroll)) return
    const element = this.slots[slot]!.element!
    this.events.push({
      type: EventType.scroll,
      surface: id,
      node: this.handle(slot),
      timeMs: event.timeStamp,
      offset: { x: element.scrollLeft, y: element.scrollTop },
      velocity: { x: 0, y: 0 },
      phase: ScrollPhase.moved,
      origin: ScrollOrigin.programmatic,
      followingEnd: false,
    })
  }

  animateScroll(node: PeachNode, x: number, y: number) {
    this.slots[this.resolve(node)]?.element?.scrollTo({
      left: x,
      top: y,
      behavior: 'smooth',
    })
  }

  scrollTo(node: PeachNode, x: number, y: number): void {
    if (!Number.isFinite(x) || !Number.isFinite(y))
      fail(PeachStatus.invalid, 'invalid scroll offset')
    if ([...this.surfaces.values()].some((surface) => surface.txn))
      fail(PeachStatus.state, 'transaction open')
    const slot = this.resolve(node)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale handle')
    const entry = this.slots[slot]!
    if (entry.state !== 'live') fail(PeachStatus.state, 'node not committed')
    if (entry.kind !== NodeKind.scroll) fail(PeachStatus.invalid, 'not scroll')
    entry.element!.scrollTo({ left: x, top: y, behavior: 'instant' })
  }
  nodeFrame(node: PeachNode): PeachRect {
    const slot = this.resolve(node)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale handle')
    const entry = this.slots[slot]!
    if (entry.state !== 'live' || !(entry.observe & Observe.frame))
      fail(PeachStatus.state, 'node not observed')
    return this.#measure(slot)
  }
  #intersections = new Map<
    number,
    { observer: IntersectionObserver; reported: PeachIntersection }
  >()
  // the browser's own observer reports each registration
  observeIntersection(
    id: number,
    target: PeachNode,
    root: PeachNode,
    margins: readonly number[],
    percentSides: number,
    thresholds: readonly number[],
  ) {
    this.unobserveIntersection(id)
    const slot = this.resolve(target)
    const element = this.slots[slot]?.element
    if (!element) fail(PeachStatus.staleHandle, 'stale handle')
    const { surface } = this.slots[slot]!
    const rect = ({ x, y, width, height }: DOMRectReadOnly) => ({ x, y, width, height })
    const observer = new IntersectionObserver(
      (entries) => {
        const registration = this.#intersections.get(id)
        if (!registration) return
        for (const entry of entries) {
          registration.reported = {
            bounds: rect(entry.boundingClientRect),
            intersection: rect(entry.intersectionRect),
            root: rect(entry.rootBounds ?? new DOMRectReadOnly()),
            ratio: entry.intersectionRatio,
            intersecting: entry.isIntersecting,
          }
          this.events.push({
            type: EventType.intersection,
            surface,
            node: target,
            timeMs: entry.time,
            id,
          })
        }
      },
      {
        root:
          root === NODE_NONE ? null : (this.slots[this.resolve(root)]?.element ?? null),
        rootMargin: margins
          .map((margin, side) => `${margin}${percentSides & (1 << side) ? '%' : 'px'}`)
          .join(' '),
        threshold: [...thresholds],
      },
    )
    observer.observe(element)
    const empty = { x: 0, y: 0, width: 0, height: 0 }
    this.#intersections.set(id, {
      observer,
      reported: {
        bounds: empty,
        intersection: empty,
        root: empty,
        ratio: 0,
        intersecting: false,
      },
    })
  }
  unobserveIntersection(id: number) {
    this.#intersections.get(id)?.observer.disconnect()
    this.#intersections.delete(id)
  }
  readIntersection(id: number): PeachIntersection {
    const registration = this.#intersections.get(id)
    if (!registration) fail(PeachStatus.staleHandle, 'no intersection registration')
    return registration.reported
  }
  // the browser's own scrollIntoView, undone, reports where each container goes
  scrollIntoView(node: PeachNode, block: ScrollAlign, inline: ScrollAlign) {
    const element = this.slots[this.resolve(node)]?.element
    if (!element) return []
    const before: [Element, number, number][] = []
    for (let at = element.parentElement; at; at = at.parentElement)
      if (getComputedStyle(at).overflow !== 'visible')
        before.push([at, at.scrollLeft, at.scrollTop])
    const names = ['start', 'center', 'end', 'nearest'] as const
    const viewport = element.ownerDocument.defaultView
    const scrollX = viewport?.scrollX ?? 0
    const scrollY = viewport?.scrollY ?? 0
    const targets: PeachScrollTarget[] = []
    try {
      element.scrollIntoView({
        block: names[block],
        inline: names[inline],
        behavior: 'instant',
      })
      for (const [at] of before) {
        const slot = this.elements.get(at)
        if (slot !== undefined)
          targets.push({ node: this.handle(slot), x: at.scrollLeft, y: at.scrollTop })
      }
    } finally {
      for (const [at, left, top] of before) {
        if (at.scrollLeft !== left || at.scrollTop !== top)
          at.scrollTo({ left, top, behavior: 'instant' })
      }
      if (viewport && (viewport.scrollX !== scrollX || viewport.scrollY !== scrollY))
        viewport.scrollTo({ left: scrollX, top: scrollY, behavior: 'instant' })
    }
    return targets
  }
  private geometryElement(node: PeachNode) {
    const slot = this.resolve(node)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale handle')
    const entry = this.slots[slot]!
    if (entry.state !== 'live') fail(PeachStatus.state, 'node not committed')
    return entry.element!
  }
  nodeBoundingClientRect(node: PeachNode): PeachRect {
    const { x, y, width, height } = this.geometryElement(node).getBoundingClientRect()
    return { x, y, width, height }
  }
  nodeGeometry(node: PeachNode): PeachNodeGeometry {
    const element = this.geometryElement(node)
    const rect = element.getBoundingClientRect()
    const parent = element instanceof HTMLElement ? element.offsetParent : null
    const parentSlot = this.slots.findIndex(
      (other) => !!parent && other.element === parent,
    )
    const offset = element instanceof HTMLElement ? element : null
    return {
      clientRect: { x: rect.x, y: rect.y, width: rect.width, height: rect.height },
      offsetRect: {
        x: offset?.offsetLeft ?? 0,
        y: offset?.offsetTop ?? 0,
        width: offset?.offsetWidth ?? 0,
        height: offset?.offsetHeight ?? 0,
      },
      contentBox: contentBox(element),
      offsetParent: parentSlot < 0 ? NODE_NONE : this.handle(parentSlot),
      clientLeft: element.clientLeft,
      clientTop: element.clientTop,
      clientWidth: element.clientWidth,
      clientHeight: element.clientHeight,
      scrollLeft: element.scrollLeft,
      scrollTop: element.scrollTop,
      scrollWidth: element.scrollWidth,
      scrollHeight: element.scrollHeight,
    }
  }
  setNestedScrollHandler(handler: NestedScrollHandler | null): void {
    if ([...this.surfaces.values()].some((surface) => surface.txn))
      fail(PeachStatus.state, 'transaction open')
    this.nested.setHandler(handler)
  }
  nestedScroll(request: NestedScrollRequest): NestedScrollResult {
    if ([...this.surfaces.values()].some((surface) => surface.txn))
      fail(PeachStatus.state, 'transaction open')
    const slot = this.resolve(request.target)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale nested scroll target')
    if (this.slots[slot]!.state !== 'live') fail(PeachStatus.state, 'node not committed')
    return this.nested.dispatch(request)
  }
  pointer(): void {
    fail(PeachStatus.invalid, 'the browser delivers input on the light web')
  }
  pointers(): void {
    fail(PeachStatus.invalid, 'the browser delivers input on the light web')
  }
  wheelResolve(): void {}
  hover(): void {
    fail(PeachStatus.invalid, 'the browser delivers input on the light web')
  }
  // peach_core_set_recognizer_state's checks, in its order
  setRecognizerState(
    recognizer: PeachRecognizer,
    state: GestureState,
    pointers = -1,
  ): void {
    if (
      [...this.surfaces.values()].some((surface) => surface.txn) ||
      !(state >= GestureState.possible && state <= GestureState.ended)
    )
      fail(PeachStatus.invalid, 'invalid recognizer state')
    const index = this.resolveRecognizer(recognizer)
    if (index < 0) fail(PeachStatus.staleHandle, 'stale handle')
    const entry = this.recognizers[index]!
    this.surfaces
      .get(this.slots[entry.slot]!.surface)
      ?.arena.setState(entry.tag, state, pointers)
  }
  drainEvents(): PeachEvent[] {
    const events = this.events
    this.events = []
    return events
  }
  // peach_closure_motion's checks, in its order
  motion(node: PeachNode, kernel: Kernel, output: number, scroll?: MotionScroll): void {
    if (!this.kernelRunner) fail(PeachStatus.host, 'motion runner is unavailable')
    const { code, pool } = kernel
    if (
      !code.length ||
      code.length > 64 ||
      output >>> 0 !== output ||
      output >= code.length ||
      pool.length > 1024 ||
      [...this.surfaces.values()].some((surface) => surface.txn)
    )
      fail(PeachStatus.invalid, 'invalid motion kernel')
    const slot = this.resolve(node)
    if (slot < 0) fail(PeachStatus.staleHandle, 'stale handle')
    if (scroll) {
      const source = this.resolve(scroll.node)
      if (source < 0) fail(PeachStatus.staleHandle, 'stale scroll source')
      if (this.slots[source]!.kind !== NodeKind.scroll)
        fail(PeachStatus.invalid, 'motion source is not a scroll node')
    }
    if (
      !code.every((instruction) => Number.isFinite(instruction[4])) ||
      !pool.every(Number.isFinite) ||
      !this.kernelRunner.validKernel(kernel)
    )
      fail(PeachStatus.invalid, 'invalid motion kernel')
    // uikit's and android's scroll offset grids run in the engine's native scroll physics,
    // which the browser personality has no use for
    if (
      code.some(
        ([op]) => op === KERNEL_OP.iosPixelRound || op === KERNEL_OP.androidEventRound,
      )
    )
      fail(PeachStatus.invalid, 'a platform scroll rounding on the light web')
    this.slots[slot]!.motion = { code: [...code], pool: [...pool], output, scroll }
  }
  frame(surface: PeachSurface, timeMs: number): void {
    const value = this.#surface(surface)
    if (!Number.isFinite(timeMs)) fail(PeachStatus.invalid, 'time')
    if (value.txn || this.resolve(value.root) < 0) fail(PeachStatus.state, 'no root')
    for (const entry of this.slots) {
      if (entry.state !== 'live' || !entry.motion || entry.surface !== surface) continue
      const values: number[] = []
      let input = timeMs
      if (entry.motion.scroll) {
        const source = this.resolve(entry.motion.scroll.node)
        if (source < 0) continue
        const element = this.slots[source]!.element!
        input = entry.motion.scroll.axis === 'x' ? element.scrollLeft : element.scrollTop
      }
      this.kernelRunner!.runKernel(entry.motion, [input], values)
      const translateY = values[entry.motion.output]!
      if (!Number.isFinite(translateY))
        fail(PeachStatus.invalid, 'nonfinite motion output')
      if (entry.translateY === translateY && entry.css?.has('transform')) continue
      entry.translateY = translateY
      const transform = `translateY(${translateY}px)`
      entry.element!.style.transform = transform
      entry.css?.set('transform', transform)
    }
    value.arena.advance(timeMs)
    this.#frames(value, timeMs)
  }
  // the browser sets every text in the first unnamed face, as it sets it in one weight
  async font(bytes: Uint8Array, family?: string): Promise<void> {
    if (family) return
    const name = `peach-font-${Math.random().toString(36).slice(2)}`
    const face = new FontFace(name, new Uint8Array(bytes))
    await face.load()
    document.fonts.add(face)
    for (const surface of this.surfaces.values())
      surface.element.style.fontFamily = JSON.stringify(name)
    this.family = name
  }
  destroy(): void {
    for (const id of [...this.surfaces.keys()]) this.destroySurface(id)
    this.nested.destroy()
    this.pointerStyle.remove()
  }
}

function validateDevice(device: PeachDevice) {
  if (
    device.personality !== Personality.none ||
    !(device.width > 0 && Number.isFinite(device.width)) ||
    !(device.height > 0 && Number.isFinite(device.height)) ||
    !(device.scale > 0 && device.scale <= 4)
  )
    fail(PeachStatus.invalid, 'the light web takes the browser personality only')
}

export async function createDomCore(
  host: HTMLElement,
  gestures: BufferSource,
  kernelRunner?: MotionRunner,
): Promise<PeachCore & PeachHtmlGeometry> {
  const [schema, module] = await Promise.all([
    styleSchemaFingerprint(),
    createGestureModule(gestures),
  ])
  return new DomCore(host, schema, module, kernelRunner)
}
