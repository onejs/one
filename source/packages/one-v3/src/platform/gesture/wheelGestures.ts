import { flatten, type GesturePlan } from '../gesturePlan'
import { RecognizerFlag, RecognizerKind } from './codes'
import { GestureArena } from './gestureArena'

export const ArenaWheelPhase = {
  delta: 0,
  end: 1,
  cancel: 2,
  pinchStart: 3,
  pinchChange: 4,
  pinchEnd: 5,
} as const
export type ArenaWheelPhase = (typeof ArenaWheelPhase)[keyof typeof ArenaWheelPhase]

export class WheelGestureArena extends GestureArena {
  wheel(
    path: number[],
    phase: ArenaWheelPhase,
    x: number,
    y: number,
    dx: number,
    dy: number,
    zoom: boolean,
    time: number,
  ): boolean {
    const values = [x, y, dx, dy, +zoom, path.length, ...path]
    this.module.write(values)
    this.module.call('peach_gesture_pointer', this.index, 10 + phase, time, values.length)
    const address = this.module.call('peach_arbitration_buffer', 1)
    return this.module.floats(address, 1)[0] !== 0
  }
  endWheel(success: boolean, time: number) {
    this.wheel(
      [],
      success ? ArenaWheelPhase.end : ArenaWheelPhase.cancel,
      0,
      0,
      0,
      0,
      false,
      time,
    )
  }
}

const HORIZONTAL_LOCK_MS = 280
const HORIZONTAL_RATIO = 1.05
const HORIZONTAL_LOCKED_RATIO = 0.35
const POINTER_UNLOCK_DIST = 6
const DEFAULT_PAGE_HEIGHT = 800

export type WheelLikeEvent = {
  readonly deltaX: number
  readonly deltaY: number
  readonly deltaMode: number
  readonly clientX: number
  readonly clientY: number
  readonly ctrlKey: boolean
  readonly metaKey: boolean
  readonly shiftKey: boolean
  readonly altKey: boolean
  readonly defaultPrevented: boolean
  readonly target: unknown
  readonly timeStamp: number
  preventDefault(): void
}

export function planUsesWheel(plan: GesturePlan): boolean {
  return flatten(plan).some((gesture) => {
    if ((gesture.declaration.descriptor.flags ?? 0) & RecognizerFlag.disabled)
      return false
    const kind = gesture.declaration.descriptor.kind
    if (kind === RecognizerKind.pan) return !!gesture.wheel
    if (kind === RecognizerKind.pinch) return gesture.wheel !== false
    return false
  })
}

export function readWheelLikeEvent(event: {
  readonly defaultPrevented: boolean
  readonly target: unknown
  readonly timeStamp?: number
  preventDefault(): void
}): WheelLikeEvent | null {
  const deltaX = Reflect.get(event, 'deltaX')
  const deltaY = Reflect.get(event, 'deltaY')
  const clientX = Reflect.get(event, 'clientX')
  const clientY = Reflect.get(event, 'clientY')
  if (
    typeof deltaX !== 'number' ||
    typeof deltaY !== 'number' ||
    typeof clientX !== 'number' ||
    typeof clientY !== 'number'
  )
    return null
  const deltaMode = Reflect.get(event, 'deltaMode')
  return {
    deltaX,
    deltaY,
    deltaMode: typeof deltaMode === 'number' ? deltaMode : 0,
    clientX,
    clientY,
    ctrlKey: Boolean(Reflect.get(event, 'ctrlKey')),
    metaKey: Boolean(Reflect.get(event, 'metaKey')),
    shiftKey: Boolean(Reflect.get(event, 'shiftKey')),
    altKey: Boolean(Reflect.get(event, 'altKey')),
    defaultPrevented: event.defaultPrevented,
    target: event.target,
    timeStamp: typeof event.timeStamp === 'number' ? event.timeStamp : performance.now(),
    preventDefault: () => event.preventDefault(),
  }
}

export function normalizeWheelDelta(
  event: Pick<WheelLikeEvent, 'deltaX' | 'deltaY' | 'deltaMode' | 'shiftKey'>,
  pageHeight = DEFAULT_PAGE_HEIGHT,
): { x: number; y: number } {
  const unit = event.deltaMode === 1 ? 16 : event.deltaMode === 2 ? pageHeight : 1
  const shiftHorizontal = event.shiftKey && event.deltaX === 0
  return {
    x: (event.deltaX || (shiftHorizontal ? event.deltaY : 0)) * unit,
    y: (shiftHorizontal ? 0 : event.deltaY) * unit,
  }
}

export function normalizeWheelZoomDelta(
  event: Pick<WheelLikeEvent, 'deltaY' | 'deltaMode'>,
  pageHeight = DEFAULT_PAGE_HEIGHT,
): number {
  const unit = event.deltaMode === 1 ? 16 : event.deltaMode === 2 ? pageHeight : 1
  return event.deltaY * unit
}

export function readSafariGestureEvent(event: Event): {
  clientX: number
  clientY: number
  scale: number
  rotation: number
  timeStamp: number
} | null {
  const clientX = Reflect.get(event, 'clientX')
  const clientY = Reflect.get(event, 'clientY')
  const scale = Reflect.get(event, 'scale')
  const rotation = Reflect.get(event, 'rotation')
  if (typeof clientX !== 'number' || typeof clientY !== 'number') return null
  return {
    clientX,
    clientY,
    scale: typeof scale === 'number' && scale > 0 ? scale : 1,
    rotation: typeof rotation === 'number' ? rotation : 0,
    timeStamp: typeof event.timeStamp === 'number' ? event.timeStamp : performance.now(),
  }
}

// mirrors browser scroll chaining: if any scrollable DOM descendant between target
// and root still has room along the wheel's dominant axis, let it scroll instead of panning.
export function domDescendantConsumesWheel(
  root: Element,
  target: unknown,
  deltaX: number,
  deltaY: number,
): boolean {
  if (!(target instanceof Element) || target === root) return false
  const view = root.ownerDocument.defaultView
  if (!view) return false
  const absX = Math.abs(deltaX)
  const absY = Math.abs(deltaY)
  let node: Element | null = target
  let depth = 0
  while (node && node !== root && depth < 64) {
    depth += 1
    const canY =
      absY > 0 &&
      node.clientHeight > 0 &&
      node.scrollHeight > node.clientHeight + 1 &&
      (deltaY < 0
        ? node.scrollTop > 0
        : node.scrollTop + node.clientHeight < node.scrollHeight - 1)
    const canX =
      absX > 0 &&
      node.clientWidth > 0 &&
      node.scrollWidth > node.clientWidth + 1 &&
      (deltaX < 0
        ? node.scrollLeft > 0
        : node.scrollLeft + node.clientWidth < node.scrollWidth - 1)
    if (canY || canX) {
      const style = view.getComputedStyle(node)
      const scrollable = (overflow: string) =>
        overflow === 'auto' || overflow === 'scroll' || overflow === 'overlay'
      if (absY >= absX) {
        if (canY && scrollable(style.overflowY)) return true
        if (canX && scrollable(style.overflowX)) return true
      } else {
        if (canX && scrollable(style.overflowX)) return true
        if (canY && scrollable(style.overflowY)) return true
      }
    }
    node = node.parentElement
  }
  return false
}

export function createHorizontalWheelLock() {
  let lockUntil = 0
  let pointerX: number | null = null
  let pointerY: number | null = null

  return {
    claim(
      dx: number,
      dy: number,
      clientX: number,
      clientY: number,
      now: number,
    ): boolean {
      const absX = Math.abs(dx)
      const absY = Math.abs(dy)
      const locked = lockUntil > now
      const mostlyHorizontal = absX > 0 && absX >= Math.max(1, absY * HORIZONTAL_RATIO)
      const continuedHorizontal =
        locked &&
        ((absX > 0 && absX >= absY * HORIZONTAL_LOCKED_RATIO) ||
          (absX === 0 && absY > 0 && absY < 2))
      if (!mostlyHorizontal && !continuedHorizontal) return false
      lockUntil = now + HORIZONTAL_LOCK_MS
      pointerX = clientX
      pointerY = clientY
      return true
    },
    onPointerMove(clientX: number, clientY: number) {
      if (pointerX === null || pointerY === null) return
      if (Math.hypot(clientX - pointerX, clientY - pointerY) >= POINTER_UNLOCK_DIST) {
        lockUntil = 0
        pointerX = null
        pointerY = null
      }
    },
    clear() {
      lockUntil = 0
      pointerX = null
      pointerY = null
    },
  }
}
