// IntersectionObserver over the core's intersection registrations: the core
// checks each target every frame and as a native scroll view scrolls, and
// reports a change in its threshold index or intersecting state
// (plans/one/one-v3/html-api-series-a.md row 9)

import {
  NODE_NONE,
  type PeachHtmlGeometry,
  type PeachIntersectionEvent,
  type PeachNode,
  type PeachRect,
} from '../../web/coreContract'
import { DOMRectReadOnly } from '../../web/dom-rect'

type Target = {
  readonly node: PeachNode
  readonly container: { readonly core: PeachHtmlGeometry }
}
type Callback = (
  entries: IntersectionObserverEntry[],
  observer: IntersectionObserver,
) => void
type Options = {
  root?: object | null
  rootMargin?: string
  threshold?: number | readonly number[]
}

const isTarget = (value: object): value is Target =>
  'node' in value && 'container' in value
const rect = ({ x, y, width, height }: PeachRect) =>
  new DOMRectReadOnly(x, y, width, height)

export class IntersectionObserverEntry {
  constructor(
    readonly time: number,
    readonly rootBounds: DOMRectReadOnly | null,
    readonly boundingClientRect: DOMRectReadOnly,
    readonly intersectionRect: DOMRectReadOnly,
    readonly isIntersecting: boolean,
    readonly intersectionRatio: number,
    readonly target: Target,
  ) {}
}

const registrations = new Map<number, [IntersectionObserver, Target, () => void]>()
const pending = new Set<IntersectionObserver>()
const activeDeliveries = new Set<Set<IntersectionObserver>>()
const purgeObserverRecords = new WeakMap<IntersectionObserver, (core: object) => void>()
let nextId = 1

export class IntersectionObserver {
  readonly root: object | null
  readonly rootMargin: string
  readonly scrollMargin = '0px 0px 0px 0px'
  readonly thresholds: readonly number[]
  #callback: Callback
  #margins: number[]
  #percentSides: number
  #targets = new Map<Target, number>()
  #records: IntersectionObserverEntry[] = []

  constructor(callback: Callback, options: Options = {}) {
    if (typeof callback !== 'function')
      throw new TypeError(
        "Failed to construct 'IntersectionObserver': parameter 1 is not of type 'Function'.",
      )
    this.#callback = callback
    this.root = options.root ?? null
    const margin = parseMargin(options.rootMargin ?? '0px')
    this.#margins = margin.map(([value]) => value)
    this.#percentSides = margin.reduce(
      (bits, [, percent], side) => bits | (+percent << side),
      0,
    )
    this.rootMargin = margin
      .map(([value, percent]) => `${value}${percent ? '%' : 'px'}`)
      .join(' ')
    const threshold = options.threshold ?? 0
    const thresholds = (typeof threshold === 'number' ? [threshold] : [...threshold]).map(
      Number,
    )
    if (thresholds.some((value) => !(value >= 0 && value <= 1)))
      throw new RangeError(
        "Failed to construct 'IntersectionObserver': Threshold values must be numbers between 0 and 1",
      )
    this.thresholds = Object.freeze(
      thresholds.length ? thresholds.sort((a, b) => a - b) : [0],
    )
    purgeObserverRecords.set(this, (core) => {
      if (this.#records.length === 0) return
      this.#records = this.#records.filter(
        (entry) => entry.target.container.core !== core,
      )
      if (this.#records.length === 0) {
        pending.delete(this)
        for (const batch of activeDeliveries) batch.delete(this)
      }
    })
  }

  observe(target: Target) {
    if (this.#targets.has(target)) return
    const id = nextId++
    this.#targets.set(target, id)
    registrations.set(id, [this, target, () => this.#targets.delete(target)])
    // a document root is the viewport, as the implicit root is
    const root = this.root && isTarget(this.root) ? this.root.node : NODE_NONE
    target.container.core.observeIntersection(
      id,
      target.node,
      root,
      this.#margins,
      this.#percentSides,
      this.thresholds,
    )
  }

  unobserve(target: Target) {
    const id = this.#targets.get(target)
    if (id === undefined) return
    this.#targets.delete(target)
    registrations.delete(id)
    target.container.core.unobserveIntersection(id)
  }

  disconnect() {
    for (const target of [...this.#targets.keys()]) this.unobserve(target)
  }

  takeRecords() {
    return this.#records.splice(0)
  }

  queue(entry: IntersectionObserverEntry) {
    this.#records.push(entry)
    pending.add(this)
  }

  deliver() {
    const records = this.#records.splice(0)
    if (records.length) this.#callback(records, this)
  }
}

export function intersectionChanged(event: PeachIntersectionEvent) {
  const registration = registrations.get(event.id)
  if (!registration) return
  const [observer, target] = registration
  const { bounds, intersection, root, ratio, intersecting } =
    event.geometry ?? target.container.core.readIntersection(event.id)
  observer.queue(
    new IntersectionObserverEntry(
      event.timeMs,
      rect(root),
      rect(bounds),
      rect(intersection),
      intersecting,
      ratio,
      target,
    ),
  )
}

// after the frame's events, as the spec's queued observer task runs
export function deliverIntersections() {
  if (pending.size === 0) return
  const batch = new Set(pending)
  pending.clear()
  activeDeliveries.add(batch)
  try {
    for (const observer of batch) {
      batch.delete(observer)
      observer.deliver()
    }
  } finally {
    activeDeliveries.delete(batch)
  }
}

export function clearIntersectionsForCore(core: object, unobserve = false) {
  for (const [id, [, target, detach]] of [...registrations]) {
    if (target.container.core !== core) continue
    registrations.delete(id)
    detach()
    if (unobserve) target.container.core.unobserveIntersection(id)
  }
  for (const observer of [...pending]) purgeObserverRecords.get(observer)?.(core)
  for (const batch of activeDeliveries) {
    for (const observer of [...batch]) purgeObserverRecords.get(observer)?.(core)
  }
}

function parseMargin(text: string) {
  const parts = String(text).trim().split(/\s+/).filter(Boolean)
  const values = parts.map((part): [number, boolean] => {
    const match = /^([+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)(px|%)$/i.exec(part)
    if (!match || parts.length > 4)
      throw new DOMException(
        "Failed to construct 'IntersectionObserver': rootMargin must be specified in pixels or percent.",
        'SyntaxError',
      )
    return [Number(match[1]), match[2] === '%']
  })
  const [top = [0, false], right = top, bottom = top, left = right] = values
  return [top, right, bottom, left]
}
