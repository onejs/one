import {
  AppState,
  codeOf as sharedCodeOf,
  EventType,
  GestureState,
  PeachStatus,
  ScrollPhase,
  TouchPhase,
  type PeachEvent,
} from '../../web/coreContract'
import { resizeEventType } from './dom-observers'
import { readHandle } from './handle'

export const EVENT_BYTES = 152
export const EVENT_CAP = 64

export function readEvents(
  v: DataView,
  offset: number,
  count: number,
  events: PeachEvent[],
  codeOf = sharedCodeOf,
) {
  let valuesChanged = false
  let at = offset
  const f = (offset: number) => v.getFloat64(at + offset, true)
  const u = (offset: number) => v.getUint32(at + offset, true)
  const point = (offset: number) => ({ x: f(offset), y: f(offset + 8) })
  for (let index = 0; index < count; index++, at += EVENT_BYTES) {
    const type = u(0)
    if (type === EventType.valuesChanged) {
      valuesChanged = true
      continue
    }
    if (type === 9) continue
    const base = {
      surface: u(4),
      node: readHandle(v, at + 8),
      timeMs: f(16),
    }
    if (type === EventType.touch) {
      const phase = codeOf(TouchPhase, u(56))
      if (phase !== undefined)
        events.push({
          ...base,
          type,
          x: f(24),
          y: f(32),
          surfaceX: f(40),
          surfaceY: f(48),
          phase,
          pointer: u(60),
          focusPress: u(64),
          modifiers: u(68),
          hit: readHandle(v, at + 72),
        })
    } else if (type === EventType.wheel) {
      events.push({
        ...base,
        type,
        surfaceX: f(24),
        surfaceY: f(32),
        deltaX: f(40),
        deltaY: f(48),
        held: u(56),
        offsetX: f(64),
        offsetY: f(72),
      })
    } else if (type === EventType.contextMenu) {
      events.push({ ...base, type, surfaceX: f(24), surfaceY: f(32) })
    } else if (
      type === EventType.textSelect ||
      type === EventType.textLink ||
      type === EventType.controlStyle ||
      type === resizeEventType
    ) {
      events.push({ ...base, type })
    } else if (type === EventType.frameChanged) {
      events.push({
        ...base,
        type,
        frame: {
          x: f(24),
          y: f(32),
          width: f(40),
          height: f(48),
        },
      })
    } else if (type === EventType.scroll) {
      const phase = codeOf(ScrollPhase, u(56))
      const report = u(60)
      if (phase !== undefined)
        events.push({
          ...base,
          type,
          offset: point(24),
          velocity: point(40),
          origin: report & 0xff,
          followingEnd: Boolean(report & 0x100),
          phase,
        })
    } else if (type === EventType.resourceLoaded || type === EventType.resourceFailed) {
      events.push({
        ...base,
        type,
        resource: u(24),
        width: f(32),
        height: f(40),
      })
    } else if (type === EventType.listProjection) {
      events.push({ ...base, type, change: u(24), run: u(28), settled: Boolean(u(32)) })
    } else if (type === EventType.listRange) {
      const first = u(24)
      const end = u(28)
      const visibleEnd = u(40)
      events.push({
        ...base,
        type,
        first,
        end,
        sequence: u(32),
        // older cores leave the visible interval zeroed
        visibleFirst: visibleEnd ? u(36) : first,
        visibleEnd: visibleEnd || end,
      })
    } else if (type === EventType.gesture) {
      const state = codeOf(GestureState, u(32))
      const oldState = codeOf(GestureState, u(36))
      if (state !== undefined && oldState !== undefined) {
        const insideFlags = u(44)
        const sourceCode = (insideFlags >>> 1) & 3
        const source = sourceCode === 2 ? 'wheel' : sourceCode === 1 ? 'pointer' : 'touch'
        events.push({
          ...base,
          type,
          recognizer: readHandle(v, at + 24),
          state,
          oldState,
          pointers: u(40),
          pointerInside: (insideFlags & 1) !== 0,
          modifiers: (insideFlags >>> 3) & 15,
          source,
          x: f(48),
          y: f(56),
          surfaceX: f(64),
          surfaceY: f(72),
          translationX: f(80),
          translationY: f(88),
          velocityX: f(96),
          velocityY: f(104),
          durationMs: f(112),
          scale: f(120),
          rotation: f(128),
          ...(source === 'pointer'
            ? { hit: readHandle(v, at + 136), focalX: 0 }
            : { focalX: f(136) }),
          focalY: f(144),
        })
      }
    } else if (type === EventType.textFailed) {
      const status = codeOf(PeachStatus, u(24))
      if (status !== undefined) events.push({ ...base, type, status })
    } else if (type === EventType.control) {
      const flags = u(32)
      const header = u(36)
      const count = header >>> 16
      const text = flags & 4
      const values = text ? [] : new Array<number>(count)
      for (let i = 0; i < values.length; i++) values[i] = f(40 + i * 8)
      events.push({
        ...base,
        type,
        kind: u(24),
        phase: u(28),
        flags,
        report: header & 0xffff,
        values,
        ...(text
          ? {
              textBytes: Array.from(
                new Uint8Array(v.buffer, v.byteOffset + at + 40, count),
              ),
            }
          : {}),
      })
    } else if (type === EventType.accessibilityActionInvoked) {
      events.push({ ...base, type, action: u(24) })
    } else if (type === EventType.intersection || type === EventType.animationFinish) {
      events.push({ ...base, type, id: u(24) })
    } else if (type === EventType.cssMotion) {
      const name = new Uint8Array(v.buffer, v.byteOffset + at + 40, u(36))
      events.push({
        ...base,
        type,
        elapsed: f(24),
        kind: u(32),
        name: new TextDecoder().decode(name),
      })
    } else if (type === EventType.appState) {
      const state = codeOf(AppState, u(24))
      if (state !== undefined) events.push({ ...base, type, state })
    }
  }
  return valuesChanged
}
