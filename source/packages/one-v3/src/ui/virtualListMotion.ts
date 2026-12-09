import { Values } from '../platform/values'
import { startItemEffect } from './itemMotion'
import { animationsFinished } from './primitives/transitions'
import { changeMotion } from './virtualListPolicy'
import type { ListHeights } from '../platform/web/listHeights'
import type { RowTransition } from './itemProjection'
import type { LayoutDriver, ListChange, VirtualListMotion } from './virtualListTypes'

export type MotionRow = {
  element: HTMLElement
  index: number
  top: number
  height: number
  measured: boolean
}

type Geometry = {
  keys: readonly string[]
  heights: ListHeights
  rows: Map<string, MotionRow>
  offset: number
  top: number
  height: number
}

type Projection = { y: number; clip: number; opacity: number }
const rest: Projection = { y: 0, clip: 0, opacity: 1 }
type Run = {
  presented(): Projection
  velocity(): number
  from: Projection
  cancel(): void
}

function visible(row: MotionRow, { top, height }: Geometry) {
  return row.top + row.height > top && row.top < top + height
}

export class VirtualListPresentation {
  private before?: Geometry
  private runs = new Map<HTMLElement, Run>()
  private effects = new Map<HTMLElement, AbortController>()
  private exiting = new Map<HTMLElement, MotionRow>()
  private retained = new WeakMap<HTMLElement, number>()
  private waiters = new Map<HTMLElement, Set<() => void>>()
  private media = matchMedia('(prefers-reduced-motion: reduce)')
  scrolling = false

  constructor() {
    this.media.addEventListener('change', this.cancel)
  }

  cancel = () => {
    for (const [element, run] of this.runs) {
      run.cancel()
      this.finish(element)
    }
  }

  dispose() {
    this.cancel()
    for (const controller of this.effects.values()) controller.abort()
    for (const element of this.waiters.keys()) this.finish(element)
    this.media.removeEventListener('change', this.cancel)
  }

  wait(element: HTMLElement, untilRemoved: AbortSignal) {
    this.retained.set(element, (this.retained.get(element) ?? 0) + 1)
    if (!element.style.clipPath) element.style.clipPath = 'inset(0px)'
    untilRemoved.addEventListener(
      'abort',
      () => {
        const count = this.retained.get(element)! - 1
        if (count) this.retained.set(element, count)
        else {
          this.retained.delete(element)
          if (element.style.clipPath === 'inset(0px)') element.style.clipPath = ''
        }
      },
      { once: true },
    )
    return new Promise<void>((resolve) => {
      let pending = this.waiters.get(element)
      if (!pending) this.waiters.set(element, (pending = new Set()))
      pending.add(resolve)
      // the resize observer gets a paint before we treat a geometry-free exit as settled.
      requestAnimationFrame(() =>
        requestAnimationFrame(() => {
          if (!this.runs.has(element)) this.finish(element)
        }),
      )
    })
  }

  detach(element: HTMLElement) {
    this.runs.get(element)?.cancel()
    this.effects.get(element)?.abort()
    this.effects.delete(element)
    this.finish(element)
  }

  private finish(element: HTMLElement, hidden = false) {
    this.runs.delete(element)
    element.style.transform = ''
    element.style.clipPath = this.retained.has(element) ? 'inset(0px)' : ''
    element.style.opacity = hidden ? '0' : ''
    const pending = this.waiters.get(element)
    this.waiters.delete(element)
    for (const resolve of pending ?? []) resolve()
  }

  scrolled(offset: number) {
    const before = this.before
    if (!before) return
    if (Math.abs(offset - before.offset) > before.height) this.cancel()
    before.top += offset - before.offset
    before.offset = offset
  }

  removals(keys: ReadonlySet<string>) {
    const result = new Map<string, MotionRow>()
    const before = this.before
    if (before && !this.media.matches && !this.scrolling) {
      for (const [key, row] of before.rows)
        if (!keys.has(key) && visible(row, before)) result.set(key, row)
    }
    return result
  }

  exit(
    element: HTMLElement,
    motion: VirtualListMotion,
    frame: MotionRow,
    done: () => void,
  ) {
    const policy = changeMotion(motion, 'remove')
    if (this.media.matches || this.scrolling || !policy) {
      done()
      return () => {}
    }
    this.exiting.set(element, frame)
    const effect = this.effect(element, policy.animate)
    const from = this.runs.get(element)?.presented() ?? rest
    const layout = policy.layout
      ? this.project(element, frame.height, from, { ...from, opacity: 0 }, policy.layout)
      : undefined
    let cancelled = false
    void Promise.allSettled([effect, layout, animationsFinished(element)]).then(() => {
      if (cancelled) return
      this.exiting.delete(element)
      done()
    })
    return (reopened?: boolean) => {
      cancelled = true
      this.exiting.delete(element)
      if (!reopened) this.detach(element)
    }
  }

  update(
    motion: VirtualListMotion | undefined,
    next: Geometry,
    changed: ReadonlyMap<string, RowTransition>,
    anchorIndex: number,
    programmatic: boolean,
  ) {
    const before = this.before
    this.before = next
    for (const element of this.runs.keys()) if (!element.isConnected) this.detach(element)
    for (const element of this.effects.keys())
      if (!element.isConnected) this.detach(element)
    if (!before || !next.height || !before.height) return
    if (this.scrolling || programmatic || this.media.matches) {
      this.cancel()
      return
    }

    const structural = before.keys !== next.keys
    const oldPositions = structural
      ? new Map(before.keys.map((key, i) => [key, i]))
      : null
    const newKeys = structural ? new Set(next.keys) : null
    const first = structural ? next.keys.findIndex((key) => oldPositions!.has(key)) : -1
    const last = structural
      ? next.keys.findLastIndex((key) => oldPositions!.has(key))
      : -1
    const moved = new Set<string>()
    if (structural) {
      const survivors = before.keys.filter((key) => newKeys!.has(key))
      for (let i = 0, kept = 0; i < next.keys.length; i++) {
        const key = next.keys[i]!
        if (oldPositions!.has(key) && survivors[kept++] !== key) moved.add(key)
      }
    }

    const immediate: { index: number; delta: number }[] = []
    let displacement: LayoutDriver | null = null
    const changes = new Map<string, ListChange>()
    if (structural) {
      for (let index = 0; index < next.keys.length; index++) {
        const key = next.keys[index]!
        if (oldPositions!.has(key)) continue
        const kind =
          first !== -1 && index < first ? 'prepend' : index > last ? 'append' : 'insert'
        const layout = next.rows.get(key)
        const driver = changeMotion(motion, kind)?.layout
        if (layout && visible(layout, next) && driver) displacement ??= driver
        else if (!driver)
          immediate.push({
            index,
            delta: next.heights.offset(index + 1) - next.heights.offset(index),
          })
        changes.set(key, kind)
      }
      let index = 0
      for (let oldIndex = 0; oldIndex < before.keys.length; oldIndex++) {
        const key = before.keys[oldIndex]!
        if (newKeys!.has(key)) {
          index++
          continue
        }
        const row = before.rows.get(key)
        const driver = changeMotion(motion, 'remove')?.layout
        if (row && visible(row, before) && driver) displacement ??= driver
        else if (!driver)
          immediate.push({
            index: index - 1,
            delta: before.heights.offset(oldIndex) - before.heights.offset(oldIndex + 1),
          })
      }
    }
    let animatedGrowth = 0
    for (const [key, row] of next.rows) {
      if (changes.has(key)) continue
      const old = before.rows.get(key)
      if (old?.element === row.element && old.measured && old.height !== row.height) {
        const policy = changeMotion(motion, 'resize', changed.get(key)?.resize)
        changes.set(key, 'resize')
        if (policy?.layout && (visible(old, before) || visible(row, next))) {
          displacement ??= policy.layout
          animatedGrowth += Math.abs(row.height - old.height)
        } else immediate.push({ index: row.index, delta: row.height - old.height })
      } else if (moved.has(key)) {
        changes.set(key, 'move')
        if (visible(row, next))
          displacement ??= changeMotion(motion, 'move')?.layout ?? null
      }
    }

    immediate.sort((a, b) => a.index - b.index)
    let total = 0
    for (const row of immediate) row.delta = total += row.delta
    const stableShift = (index: number) => {
      let lo = 0
      let hi = immediate.length
      while (lo < hi) {
        const mid = (lo + hi) >>> 1
        if (immediate[mid]!.index < index) lo = mid + 1
        else hi = mid
      }
      return immediate[lo - 1]?.delta ?? 0
    }
    const anchorShift = stableShift(anchorIndex)
    // an inserted row rides with the survivor above it, so a list holding its end
    // reveals the row from the old end instead of over the rows still settling
    const survivorShift = (index: number) => {
      while (index-- > 0) {
        const key = next.keys[index]!
        if (oldPositions && !oldPositions.has(key)) continue
        const row = next.rows.get(key)
        const old = before.rows.get(key)
        if (!row || old?.element !== row.element) break
        return (
          old.top -
          before.offset -
          (row.top - next.offset) +
          stableShift(index) -
          anchorShift
        )
      }
      return 0
    }
    for (const [key, row] of next.rows) {
      const returning = this.exiting.get(row.element)
      const old = before.rows.get(key) ?? returning
      const same = old?.element === row.element
      if (!visible(row, next) && !(same && visible(old, before))) continue
      const kind = changes.get(key)
      const policy =
        kind &&
        changeMotion(
          motion,
          kind,
          kind === 'resize' ? changed.get(key)?.resize : undefined,
        )
      if (returning) this.effects.get(row.element)?.abort()
      if (policy && policy.animate) this.effect(row.element, policy.animate)
      const ownDriver = policy && policy.layout
      const driver = ownDriver || (same ? displacement : null)
      if (!driver) {
        if (returning) this.detach(row.element)
        continue
      }

      const previous = this.runs.get(row.element)
      const current =
        previous?.presented() ??
        (returning && row.element.style.opacity === '0' ? { ...rest, opacity: 0 } : rest)
      const clip = same
        ? current.clip + (kind === 'resize' && ownDriver ? row.height - old.height : 0)
        : row.height
      const y = same
        ? current.y +
          old.top -
          before.offset -
          (row.top - next.offset) +
          stableShift(row.index) -
          anchorShift
        : !returning && (kind === 'prepend' || kind === 'append' || kind === 'insert')
          ? survivorShift(row.index)
          : 0
      if (Math.abs(y) > next.height + animatedGrowth) {
        this.detach(row.element)
        continue
      }
      if (
        !returning &&
        Math.abs(y - current.y) < 0.01 &&
        Math.abs(clip - current.clip) < 0.01
      )
        continue
      this.project(
        row.element,
        row.height,
        { y, clip, opacity: current.opacity },
        rest,
        driver,
        previous,
      )
    }
  }

  private effect(
    element: HTMLElement,
    animate: NonNullable<ReturnType<typeof changeMotion>>['animate'],
  ) {
    this.effects.get(element)?.abort()
    const controller = new AbortController()
    this.effects.set(element, controller)
    return startItemEffect(animate, element, controller.signal).finally(() => {
      if (this.effects.get(element) === controller) this.effects.delete(element)
    })
  }

  private project(
    element: HTMLElement,
    height: number,
    from: Projection,
    to: Projection,
    driver: LayoutDriver,
    previous?: Run,
  ) {
    const span = Math.abs(from.y - to.y) > 0.01 ? from.y - to.y : from.clip - to.clip
    const velocity =
      span && previous
        ? ((Math.abs(from.y - to.y) > 0.01 ? -previous.from.y : -previous.from.clip) *
            previous.velocity()) /
          -span
        : 0
    this.runs.get(element)?.cancel()
    const controller = new AbortController()
    const owned = typeof driver !== 'function'
    let sample: ReturnType<typeof Values.value<number>>
    let completion: PromiseLike<unknown>
    if (typeof driver === 'function') {
      const { progress, finished } = driver(controller.signal)
      sample = progress
      completion = finished
    } else {
      sample = Values.value(0)
      completion = sample.setSource(
        driver.kind === 'spring'
          ? {
              ...driver,
              to: 1,
              config: { ...driver.config, velocity: velocity || driver.config.velocity },
            }
          : driver.kind === 'timing'
            ? { ...driver, to: 1 }
            : driver,
      )
    }
    let presented = from
    const clips = from.clip !== 0 || to.clip !== 0
    const paint = () => {
      const raw = sample.get()
      const p = Number.isFinite(raw) ? raw : 0
      presented = {
        y: from.y + (to.y - from.y) * p,
        clip: from.clip + (to.clip - from.clip) * p,
        opacity: from.opacity + (to.opacity - from.opacity) * p,
      }
      const { y, clip, opacity } = presented
      element.style.transform = y ? `translate3d(0px, ${y}px, 0px)` : ''
      // clip relative to the live bottom edge so sudden row growth + followEnd scroll
      // never slices off newly visible content with a stale pre-growth height polygon.
      const bottomInset = Math.max(0, clip)
      element.style.clipPath = clips
        ? `inset(0px 0px ${bottomInset}px 0px)`
        : this.retained.has(element)
          ? 'inset(0px)'
          : ''
      element.style.opacity =
        opacity === 1 ? '' : String(Math.max(0, Math.min(1, opacity)))
    }
    const unsubscribe = sample.subscribe(paint)
    const run: Run = {
      from,
      presented: () => presented,
      velocity: () => sample.velocity(),
      cancel() {
        unsubscribe()
        controller.abort()
        if (owned) sample.stopAnimation()
      },
    }
    this.runs.set(element, run)
    paint()
    return Promise.resolve(completion)
      .catch(() => {})
      .then(() => {
        run.cancel()
        if (this.runs.get(element) === run) this.finish(element, to.opacity === 0)
      })
  }
}
