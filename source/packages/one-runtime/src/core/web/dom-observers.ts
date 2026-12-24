// resize observation delivery after core layout, including depth-ordered updates.

import {
  NODE_NONE,
  Observe,
  type PeachCore,
  type PeachResizeBox,
} from '../../web/coreContract'
import { DOMRectReadOnly } from '../../web/dom-rect'
import type { PeachInstance } from '../../web/react-client'

type Size = { readonly inlineSize: number; readonly blockSize: number }

export class ResizeObserverEntry {
  constructor(
    readonly target: PeachInstance,
    readonly contentRect: DOMRectReadOnly,
    readonly borderBoxSize: readonly Size[],
    readonly contentBoxSize: readonly Size[],
    readonly devicePixelContentBoxSize: readonly Size[],
  ) {}
}

type SizeOffset = 2 | 4 | 6
type Observation = { at: SizeOffset; width: number; height: number }
type Change = {
  target: PeachInstance
  observation: Observation
  measured: PeachResizeBox
}
type TargetObservers = Map<ResizeObserver, Observation>
const observedTargets = new Map<PeachInstance, TargetObservers>()
const dirtyTargets = new WeakMap<PeachCore, Set<PeachInstance>>()
const contentTargets = new WeakMap<PeachCore, Set<PeachInstance>>()

export const resizeEventType = 19
const resizeObserveBit = 64

let hasObservedTargets = false

export function resizeObserve(target: PeachInstance) {
  if (!hasObservedTargets || !observedTargets.has(target)) return 0
  return target.container.core.resizeBox ? resizeObserveBit : Observe.frame
}

function targetsFor(index: WeakMap<PeachCore, Set<PeachInstance>>, core: PeachCore) {
  let targets = index.get(core)
  if (!targets) index.set(core, (targets = new Set()))
  return targets
}

const boxIndex = {
  'content-box': 2,
  'border-box': 4,
  'device-pixel-content-box': 6,
} as const
const zero: PeachResizeBox = [0, 0, 0, 0, 0, 0, 0, 0]
const size = (values: PeachResizeBox, at: SizeOffset) => [
  { inlineSize: values[at]!, blockSize: values[at + 1]! },
]

function measure(target: PeachInstance): PeachResizeBox {
  const core = target.container.core
  if (core.resizeBox) return target.node > NODE_NONE ? core.resizeBox(target.node) : zero
  if (!target.isConnected) return zero
  const { offsetRect, contentBox, clientLeft, clientTop } = target.geometry()
  const scale = core.styleViewport?.().scale
  if (scale === undefined)
    throw new Error('a resize observer needs the core style viewport')
  return [
    contentBox.x - clientLeft,
    contentBox.y - clientTop,
    contentBox.width,
    contentBox.height,
    offsetRect.width,
    offsetRect.height,
    Math.round(contentBox.width * scale),
    Math.round(contentBox.height * scale),
  ]
}

const isElement = (parent: object | null): parent is PeachInstance =>
  !!parent && 'container' in parent
const depth = (target: PeachInstance) => {
  let count = 0
  for (let at: object | null = target.parent; isElement(at); at = at.parent) count++
  return count
}

export class ResizeObserver {
  private targets = new Set<PeachInstance>()

  constructor(
    private callback: (entries: ResizeObserverEntry[], observer: ResizeObserver) => void,
  ) {
    if (typeof callback !== 'function')
      throw new TypeError(
        "Failed to construct 'ResizeObserver': parameter 1 is not of type 'Function'.",
      )
  }

  observe(target: PeachInstance, options?: { box?: keyof typeof boxIndex }) {
    const at = boxIndex[options?.box ?? 'content-box']
    if (!at) throw new TypeError('Invalid ResizeObserver box.')
    const existing = observedTargets.get(target)
    if (existing?.get(this)?.at === at) return
    const observations = existing ?? new Map()
    observations.set(this, { at, width: -1, height: -1 })
    this.targets.add(target)
    if (!existing) {
      hasObservedTargets = true
      observedTargets.set(target, observations)
    }
    if (!existing || target.container.core.resizeBox) target.refreshObserved()
    updateContentTarget(target, observations)
    markResizeTarget(target)
    target.container.core.requestFrame?.()
  }

  unobserve(target: PeachInstance) {
    if (!this.targets.delete(target)) return
    const observations = observedTargets.get(target)!
    observations.delete(this)
    updateContentTarget(target, observations)
    if (!observations.size) {
      observedTargets.delete(target)
      dirtyTargets.get(target.container.core)?.delete(target)
      target.refreshObserved()
    }
  }

  disconnect() {
    for (const target of this.targets) this.unobserve(target)
  }

  deliver(active: Change[]) {
    let shallowest = Infinity
    const entries = active.map(({ target, observation, measured }) => {
      observation.width = measured[observation.at]
      observation.height = measured[observation.at + 1]!
      shallowest = Math.min(shallowest, depth(target))
      return new ResizeObserverEntry(
        target,
        new DOMRectReadOnly(measured[0], measured[1], measured[2], measured[3]),
        size(measured, 4),
        size(measured, 2),
        size(measured, 6),
      )
    })
    this.callback(entries, this)
    return shallowest
  }
}

function updateContentTarget(target: PeachInstance, observations: TargetObservers) {
  const core = target.container.core
  if (core.resizeBox) return
  if ([...observations.values()].some(({ at }) => at !== 4))
    targetsFor(contentTargets, core).add(target)
  else contentTargets.get(core)?.delete(target)
}

export function markResizeTarget(target: PeachInstance) {
  if (!hasObservedTargets || !observedTargets.has(target)) return
  return targetsFor(dirtyTargets, target.container.core).add(target)
}

// padding and borders can change the content box without changing the frame.
export function markResizeCommit(core: PeachCore) {
  const targets = contentTargets.get(core)
  if (!targets?.size) return
  const pending = targetsFor(dirtyTargets, core)
  for (const target of targets) pending.add(target)
  core.requestFrame?.()
}

// the spec's broadcast loop: deliver, then look again only deeper than the
// shallowest target just delivered
export function deliverResizeObservations(core: PeachCore) {
  if (!dirtyTargets.get(core)?.size) return false
  const deferred = new Set<PeachInstance>()
  let below = -1
  for (;;) {
    const dirty = dirtyTargets.get(core)
    if (!dirty?.size) break
    dirtyTargets.delete(core)
    const pending = new Map<ResizeObserver, Change[]>()
    for (const target of dirty) {
      const observations = observedTargets.get(target)
      if (!observations) continue
      if (below >= 0 && depth(target) <= below) {
        deferred.add(target)
        continue
      }
      const measured = measure(target)
      for (const [observer, observation] of observations) {
        const { at, width, height } = observation
        if (measured[at] === width && measured[at + 1] === height) continue
        const active = { target, observation, measured }
        const entries = pending.get(observer)
        if (entries) entries.push(active)
        else pending.set(observer, [active])
      }
    }
    let shallowest = Infinity
    for (const [observer, active] of pending)
      shallowest = Math.min(shallowest, observer.deliver(active))
    if (pending.size) below = shallowest
  }
  for (const target of deferred) markResizeTarget(target)
  if (deferred.size) core.requestFrame?.()
  return below >= 0
}
