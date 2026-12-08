import { sameRecord } from '../../ios/container-record'
import type { PeachCore, PeachSurface } from '../../web/coreContract'
import type { PeachInstance } from '../../web/react-client'

type Boundary = { node: PeachInstance; offset: number }
type Endpoints = { anchor: Boundary; focus: Boundary }
const wholeNode = 0xffffffffffffffffn
const empty = new Uint8Array()
const encoder = new TextEncoder()
const decoder = new TextDecoder()

function length(node: PeachInstance) {
  return node.nodeValue?.length ?? node.children.length
}

function boundary(node: PeachInstance, offset: number): Boundary {
  if (!Number.isInteger(offset) || offset < 0 || offset > length(node))
    throw new DOMException('The offset exceeds the node length', 'IndexSizeError')
  return { node, offset }
}

function branch(node: PeachInstance) {
  const path: PeachInstance[] = []
  for (let at: PeachInstance | null = node; at; at = at.parentElement) path.unshift(at)
  return path
}

function compare(a: Boundary, b: Boundary) {
  if (a.node === b.node) return a.offset - b.offset
  const left = branch(a.node)
  const right = branch(b.node)
  let shared = 0
  while (shared < left.length && left[shared] === right[shared]) shared++
  const parent = left[shared - 1]
  if (!parent) return 0
  const i = parent.children.indexOf(left[shared]!)
  const j = parent.children.indexOf(right[shared]!)
  if (shared === left.length) return a.offset <= j ? -1 : 1
  if (shared === right.length) return b.offset <= i ? 1 : -1
  return i - j
}

function ordered(anchor: Boundary, focus: Boundary): [Boundary, Boundary] {
  return compare(anchor, focus) <= 0 ? [anchor, focus] : [focus, anchor]
}

function writePoint(view: DataView, at: number, { node, offset }: Boundary) {
  const value = node.nodeValue
  const child = value === null ? node.children[offset] : undefined
  if (
    value &&
    offset > 0 &&
    /[\uDC00-\uDFFF]/.test(value[offset] ?? '') &&
    /[\uD800-\uDBFF]/.test(value[offset - 1]!)
  )
    offset--
  view.setBigUint64(at, BigInt((child ?? node).node), true)
  view.setBigUint64(
    at + 8,
    value === null
      ? child || offset === 0
        ? 0n
        : wholeNode
      : BigInt(encoder.encode(value.slice(0, offset)).length),
    true,
  )
}

export class PeachRange {
  private start?: Boundary
  private end?: Boundary
  private change?: () => void

  get startContainer() {
    return this.start?.node ?? null
  }
  get endContainer() {
    return this.end?.node ?? null
  }
  get startOffset() {
    return this.start?.offset ?? 0
  }
  get endOffset() {
    return this.end?.offset ?? 0
  }
  get collapsed() {
    return (
      this.startContainer === this.endContainer && this.startOffset === this.endOffset
    )
  }
  get commonAncestorContainer() {
    if (!this.start || !this.end) return null
    const endPath = new Set(branch(this.end.node))
    return branch(this.start.node).findLast((node) => endPath.has(node)) ?? null
  }
  setStart(node: PeachInstance, offset: number) {
    const start = boundary(node, offset)
    this.replace(start, this.end && compare(start, this.end) <= 0 ? this.end : start)
  }
  setEnd(node: PeachInstance, offset: number) {
    const end = boundary(node, offset)
    this.replace(this.start && compare(this.start, end) <= 0 ? this.start : end, end)
  }
  selectNodeContents(node: PeachInstance) {
    this.replace({ node, offset: 0 }, { node, offset: length(node) })
  }
  collapse(toStart = false) {
    const point = toStart ? this.start : this.end
    if (point) this.replace(point, point)
  }
  cloneRange() {
    const range = new PeachRange()
    if (this.start && this.end) range.replace(this.start, this.end)
    return range
  }
  toString() {
    const start = this.start
    const end = this.end
    const root = this.commonAncestorContainer
    if (!start || !end || !root || this.collapsed) return ''
    const parts: string[] = []
    const visit = (node: PeachInstance) => {
      const first = { node, offset: 0 }
      const last = { node, offset: length(node) }
      if (compare(last, start) <= 0 || compare(first, end) >= 0) return
      if (node.nodeValue === null) for (const child of node.children) visit(child)
      else
        parts.push(
          node.nodeValue.slice(
            node === start.node ? start.offset : 0,
            node === end.node ? end.offset : undefined,
          ),
        )
    }
    visit(root)
    return parts.join('')
  }
  endpoints(): Endpoints | undefined {
    if (this.start && this.end) return { anchor: this.start, focus: this.end }
  }
  replace(start: Boundary, end: Boundary) {
    this.start = start
    this.end = end
    this.change?.()
  }
  observe(change?: () => void) {
    this.change = change
  }
}

export class PeachSelection {
  private range?: PeachRange
  private endpoints?: Endpoints
  private packet = new Uint8Array(32)
  private sent = new Uint8Array(32)

  constructor(
    private core?: PeachCore,
    private surface?: PeachSurface,
    private lookup?: (node: number) => PeachInstance | undefined,
    private changed?: () => void,
  ) {}

  private io(command: number, request = empty, reply = empty) {
    if (this.surface !== undefined)
      return this.core?.selection?.(this.surface, command, request, reply) ?? 0
    return 0
  }

  sync() {
    if (!this.io(1, empty, this.packet) || sameRecord(this.packet, this.sent)) return
    this.sent.set(this.packet)
    const view = new DataView(this.packet.buffer)
    const point = (at: number) => {
      const node = this.lookup?.(Number(view.getBigUint64(at, true)))
      if (node) {
        const byte = view.getBigUint64(at + 8, true)
        const text = node.nodeValue
        return {
          node,
          offset:
            byte === wholeNode
              ? length(node)
              : text === null
                ? 0
                : decoder.decode(encoder.encode(text).subarray(0, Number(byte))).length,
        }
      }
    }
    const anchor = point(0)
    const focus = point(16)
    this.range?.observe()
    this.range = undefined
    this.endpoints = undefined
    if (anchor && focus) {
      this.endpoints = { anchor, focus }
      this.range = new PeachRange()
      this.range.replace(...ordered(anchor, focus))
      this.watchRange(this.range)
    }
    this.changed?.()
  }

  private watchRange(range: PeachRange) {
    range.observe(() => this.update(range, range.endpoints()))
  }

  private update(range?: PeachRange, endpoints?: Endpoints) {
    this.packet.fill(0)
    if (endpoints) {
      if (!endpoints.anchor.node.node || !endpoints.focus.node.node) return
      const view = new DataView(this.packet.buffer)
      writePoint(view, 0, endpoints.anchor)
      writePoint(view, 16, endpoints.focus)
    }
    if (this.core?.selection && !this.io(0, this.packet)) return
    this.sent.set(this.packet)
    this.range?.observe()
    this.range = range
    this.endpoints = endpoints
    if (range) this.watchRange(range)
    this.changed?.()
  }

  get anchorNode() {
    this.sync()
    return this.endpoints?.anchor.node ?? null
  }
  get anchorOffset() {
    this.sync()
    return this.endpoints?.anchor.offset ?? 0
  }
  get focusNode() {
    this.sync()
    return this.endpoints?.focus.node ?? null
  }
  get focusOffset() {
    this.sync()
    return this.endpoints?.focus.offset ?? 0
  }
  get rangeCount() {
    this.sync()
    return Number(Boolean(this.range))
  }
  get isCollapsed() {
    this.sync()
    return this.range?.collapsed ?? true
  }
  get type() {
    return this.rangeCount === 0 ? 'None' : this.isCollapsed ? 'Caret' : 'Range'
  }
  get direction() {
    this.sync()
    if (!this.endpoints || this.isCollapsed) return 'none'
    return compare(this.endpoints.anchor, this.endpoints.focus) > 0
      ? 'backward'
      : 'forward'
  }
  getRangeAt(index: number) {
    this.sync()
    if (index !== 0 || !this.range)
      throw new DOMException('There is no range at this index', 'IndexSizeError')
    return this.range
  }
  addRange(range: PeachRange) {
    if (!this.rangeCount) this.update(range, range.endpoints())
  }
  removeRange(range: PeachRange) {
    if (!this.rangeCount || this.range !== range)
      throw new DOMException('The range is not in this selection', 'NotFoundError')
    this.removeAllRanges()
  }
  removeAllRanges() {
    this.update()
  }
  selectAllChildren(node: PeachInstance) {
    this.setBaseAndExtent(node, 0, node, length(node))
  }
  setBaseAndExtent(
    anchorNode: PeachInstance,
    anchorOffset: number,
    focusNode: PeachInstance,
    focusOffset: number,
  ) {
    const anchor = boundary(anchorNode, anchorOffset)
    const focus = boundary(focusNode, focusOffset)
    if (anchorNode.container !== focusNode.container) return
    const range = new PeachRange()
    range.replace(...ordered(anchor, focus))
    this.update(range, { anchor, focus })
  }
  collapse(node: PeachInstance | null, offset = 0) {
    if (node) this.setBaseAndExtent(node, offset, node, offset)
    else this.removeAllRanges()
  }
  extend(node: PeachInstance, offset = 0) {
    const anchor = this.anchorNode
    if (!anchor) throw new DOMException('The selection is empty', 'InvalidStateError')
    this.setBaseAndExtent(anchor, this.anchorOffset, node, offset)
  }
  toString() {
    if (!this.core?.selection) return this.range?.toString() ?? ''
    const bytes = this.io(2)
    if (!bytes) return ''
    const text = new Uint8Array(bytes)
    this.io(2, empty, text)
    return decoder.decode(text)
  }
}
