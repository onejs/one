// the web's element geometry and scroll members on a native ref, read from the
// core's peach_node_read_geometry and written through its scroll offsets
// (plans/one/one-v3/html-api-series-a.md rows 1 to 6)

import {
  NODE_NONE,
  ScrollAlign,
  type PeachCore,
  type PeachHtmlGeometry,
  type PeachNode,
  type PeachNodeGeometry,
} from '../../web/coreContract'
import { DOMRect } from '../../web/dom-rect'
import { DOMList } from './dom-list'
import { scrollAnimationStarted } from './dom-scroll'

export class DOMRectList extends DOMList<DOMRect> {}

export type ScrollBehavior = 'auto' | 'instant' | 'smooth'
export type ScrollToOptions = { left?: number; top?: number; behavior?: ScrollBehavior }

type GeometryContainer = {
  core: PeachCore & PeachHtmlGeometry
  root: { node: PeachNode }
  nodes: Map<PeachNode, ElementGeometry>
}

const EMPTY: PeachNodeGeometry = {
  clientRect: { x: 0, y: 0, width: 0, height: 0 },
  offsetRect: { x: 0, y: 0, width: 0, height: 0 },
  contentBox: { x: 0, y: 0, width: 0, height: 0 },
  offsetParent: NODE_NONE,
  clientLeft: 0,
  clientTop: 0,
  clientWidth: 0,
  clientHeight: 0,
  scrollLeft: 0,
  scrollTop: 0,
  scrollWidth: 0,
  scrollHeight: 0,
}

// cssom view normalizes a scroll coordinate: a non-finite value is zero
const coordinate = (value: number | undefined, current: number) =>
  value === undefined ? current : Number.isFinite(+value) ? +value : 0

// the members an element ref and the document's root elements share
export abstract class ElementGeometry {
  abstract readonly node: PeachNode
  abstract readonly container: GeometryContainer
  abstract readonly id: string
  abstract readonly tagName: string

  // a removed element has no box and does not scroll, as when detached in a browser
  get isConnected() {
    const { node, container } = this
    return (
      node !== NODE_NONE &&
      (node === container.root.node || container.nodes.get(node) === this)
    )
  }

  // the node whose computed style answers for a property
  styleNode(_property: string) {
    return this.node
  }

  geometry(): PeachNodeGeometry {
    return this.isConnected ? this.container.core.nodeGeometry(this.node) : EMPTY
  }

  getBoundingClientRect() {
    const { x, y, width, height } = this.isConnected
      ? this.container.core.nodeBoundingClientRect(this.node)
      : EMPTY.clientRect
    return new DOMRect(x, y, width, height)
  }

  getClientRects() {
    const rects = this.isConnected
      ? (this.container.core.nodeClientRects?.(this.node) ?? [])
      : []
    return new DOMRectList(
      rects.map(({ x, y, width, height }) => new DOMRect(x, y, width, height)),
    )
  }

  get offsetParent(): ElementGeometry | null {
    const { offsetParent } = this.geometry()
    if (offsetParent === NODE_NONE) return null
    return (
      this.container.nodes.get(offsetParent) ??
      (offsetParent === this.container.root.node ? rootElement(this.container) : null)
    )
  }

  get offsetLeft() {
    return Math.round(this.geometry().offsetRect.x)
  }

  get offsetTop() {
    return Math.round(this.geometry().offsetRect.y)
  }

  get offsetWidth() {
    return Math.round(this.geometry().offsetRect.width)
  }

  get offsetHeight() {
    return Math.round(this.geometry().offsetRect.height)
  }

  get clientLeft() {
    return Math.round(this.geometry().clientLeft)
  }

  get clientTop() {
    return Math.round(this.geometry().clientTop)
  }

  get clientWidth() {
    return Math.round(this.geometry().clientWidth)
  }

  get clientHeight() {
    return Math.round(this.geometry().clientHeight)
  }

  get scrollWidth() {
    return Math.round(this.geometry().scrollWidth)
  }

  get scrollHeight() {
    return Math.round(this.geometry().scrollHeight)
  }

  get scrollLeft() {
    return this.geometry().scrollLeft
  }

  set scrollLeft(left: number) {
    this.scrollTo({ left })
  }

  get scrollTop() {
    return this.geometry().scrollTop
  }

  set scrollTop(top: number) {
    this.scrollTo({ top })
  }

  // smooth runs the host's own animated scroll; the browser core has none, so
  // there it jumps
  scrollTo(options?: ScrollToOptions | number, y?: number) {
    const { scrollLeft, scrollTop } = this.geometry()
    const target: ScrollToOptions =
      typeof options === 'number' || y !== undefined
        ? { left: Number(options), top: Number(y) }
        : (options ?? {})
    if (!this.isConnected) return
    const { core } = this.container
    const left = coordinate(target.left, scrollLeft)
    const top = coordinate(target.top, scrollTop)
    if (left === scrollLeft && top === scrollTop) return
    if (target.behavior === 'smooth' && core.animateScroll) {
      scrollAnimationStarted(this)
      core.animateScroll(this.node, left, top)
    } else core.scrollTo(this.node, left, top)
  }

  // the core picks each scroll container's offset; each scrolls as scrollTo does
  scrollIntoView(options?: boolean | ScrollIntoViewOptions) {
    const {
      block = 'start',
      inline = 'nearest',
      behavior,
    }: ScrollIntoViewOptions = typeof options === 'object' && options
      ? options
      : { block: options === false ? 'end' : 'start' }
    // chromium ignores a call with an unknown alignment
    if (!Object.hasOwn(ScrollAlign, block) || !Object.hasOwn(ScrollAlign, inline)) return
    if (!this.isConnected) return
    const { container } = this
    for (const { node, x, y } of container.core.scrollIntoView(
      this.node,
      ScrollAlign[block],
      ScrollAlign[inline],
    )) {
      const owner =
        container.nodes.get(node) ??
        (node === container.root.node ? rootElement(container) : undefined)
      if (owner) owner.scrollTo({ left: x, top: y, behavior })
      else container.core.scrollTo(node, x, y)
    }
  }

  scroll(options?: ScrollToOptions | number, y?: number) {
    this.scrollTo(options, y)
  }

  scrollBy(options?: ScrollToOptions | number, y?: number) {
    const { scrollLeft, scrollTop } = this.geometry()
    const delta =
      typeof options === 'number' || y !== undefined
        ? { left: Number(options), top: Number(y) }
        : (options ?? {})
    this.scrollTo({
      left: scrollLeft + coordinate(delta.left, 0),
      top: scrollTop + coordinate(delta.top, 0),
      behavior: typeof options === 'object' ? options.behavior : undefined,
    })
  }
}

// the client root the core lays the document out in, which plays body and,
// until the app renders its own html element, the document element
class RootElement extends ElementGeometry {
  constructor(readonly container: GeometryContainer) {
    super()
  }

  get node() {
    return this.container.root.node
  }

  get id() {
    return ''
  }

  get tagName() {
    return 'BODY'
  }
}

const roots = new WeakMap<GeometryContainer, RootElement>()

export function rootElement(container: GeometryContainer) {
  let root = roots.get(container)
  if (!root) roots.set(container, (root = new RootElement(container)))
  return root
}
