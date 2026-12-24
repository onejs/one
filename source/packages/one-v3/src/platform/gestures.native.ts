import { nodeEvents } from '@one/runtime/native/event-handlers'
import { onGesturePointers } from '@one/runtime/native/gesture-pointers'
import { isValue } from '@one/runtime/value/client'
// oxlint-disable-next-line no-restricted-imports -- the bundler picks this module's platform file from the relative path
import { valueBackend } from '@one/runtime/value/transport'
import { Commit } from '@one/runtime/web/commit'
import {
  EventType,
  GestureState,
  PointerPhase,
  type PeachRecognizer,
} from '@one/runtime/web/coreContract'
import { commitHostMutation, PeachInstance } from '@one/runtime/web/react-client'
import { mountGestures } from './gesture/gestures'
import {
  createSlot,
  Gestures as gestureMethods,
  declarations,
  deliver,
  dispatchPointers,
  flatten,
  gestureOutputKeys,
  attachGesturePlan,
  useGesturePlan,
  type Gesture,
  type GestureControl,
  type GesturePlan,
  type GestureScroll,
  type Point,
  type Pointer,
  type PointerBatch,
} from './gesturePlan'
import type { GesturePointer } from './gesture/gestureContract'
import type {} from '@one/runtime/native/hostCallContract'

export type * from './gesturePlan'

const phaseNames = ['down', 'move', 'up', 'cancel'] as const

function pointerBatch(
  phase: PointerPhase,
  points: readonly GesturePointer[],
): PointerBatch {
  const pointer = (point: GesturePointer): Pointer => ({
    id: point.pointer,
    x: point.x,
    y: point.y,
    windowX: point.surfaceX,
    windowY: point.surfaceY,
  })
  const lifted = phase === PointerPhase.up || phase === PointerPhase.cancel
  return {
    phase: phaseNames[phase],
    pointers: points.filter((point) => !lifted || point.stationary).map(pointer),
    changed: points.filter((point) => !point.stationary).map(pointer),
  }
}

function scrollHandle(scrollId: number): GestureScroll {
  const read = (): Point => {
    const value = __peachCall('gestureScrollOffset', scrollId)
    return value ? { x: value[0], y: value[1] } : { x: 0, y: 0 }
  }
  return {
    get offset() {
      return read()
    },
    hold(offset) {
      if (offset === undefined || (offset.x === undefined && offset.y === undefined)) {
        const current = read()
        __peachCall('gestureScrollHold', scrollId, 1, current.x, 1, current.y)
        return
      }
      __peachCall(
        'gestureScrollHold',
        scrollId,
        offset.x !== undefined ? 1 : 0,
        offset.x ?? 0,
        offset.y !== undefined ? 1 : 0,
        offset.y ?? 0,
      )
    },
    release() {
      __peachCall('gestureScrollRelease', scrollId)
    },
  }
}

function control(
  instance: PeachInstance,
  handle: PeachRecognizer,
  pointers: number,
): GestureControl {
  const set = (state: GestureState) =>
    instance.container.core.setRecognizerState(handle, state, pointers)
  return {
    activate: () => set(GestureState.active),
    fail: () => set(GestureState.failed),
    end: () => set(GestureState.ended),
    scroll(axis) {
      const id = __peachCall('gestureScrollFind', handle, axis === 'x' ? 0 : 1)
      return id ? scrollHandle(id) : null
    },
  }
}

function mount(target: unknown, plan: GesturePlan, current: () => Gesture[]) {
  if (!(target instanceof PeachInstance)) {
    throw new Error('useGesture requires a mounted One element')
  }
  const { container, node } = target
  const transaction = new Commit(container.core, container.surface)
  const binding = mountGestures(transaction, node, declarations(plan))
  transaction.commit()
  binding.resolveHandles((handle) => transaction.recognizer(handle))
  const gestures = flatten(plan)
  const slots = gestures.map(createSlot)
  const releases: (() => void)[] = []
  const unmount = () => {
    if (container.nodes.get(node) === target)
      commitHostMutation(target, (update) => binding.remove(update))
    for (const release of releases) release()
  }
  try {
    binding.handles.forEach((handle, index) => {
      const gesture = gestures[index]!
      const ids = BigUint64Array.from(
        gestureOutputKeys.map((key) => {
          const output = gesture.outputs?.[key]
          if (!output) return 0n
          if (!isValue(output))
            throw new Error('a native gesture output requires a One value')
          const attached = output.attachGesture(container.core)
          releases.push(attached.release)
          return attached.id
        }),
      )
      const { translationX, translationY } = gesture.changeThresholds ?? {}
      const record = new Uint8Array(ids.byteLength + 32)
      record.set(new Uint8Array(ids.buffer))
      const view = new DataView(record.buffer)
      ;[
        translationX?.[0],
        translationX?.[1],
        translationY?.[0],
        translationY?.[1],
      ].forEach((threshold, offset) =>
        view.setFloat64(ids.byteLength + offset * 8, threshold ?? NaN, true),
      )
      valueBackend(container.core).bindGesture(
        handle,
        record,
        !!gesture.handlers.onChange,
      )
      const beforeStart = !gesture.custom && !gesture.handlers.onPointers
      if (beforeStart && !gesture.handlers.onPointersBeforeStart) return
      releases.push(
        onGesturePointers(
          container.core,
          handle,
          (phase, points) => {
            const gesture = current()[index]
            if (gesture)
              dispatchPointers(
                slots[index]!,
                gesture,
                pointerBatch(phase, points),
                (pointers) => control(target, handle, pointers),
              )
          },
          beforeStart,
        ),
      )
    })
  } catch (error) {
    unmount()
    throw error
  }
  const unsubscribe = nodeEvents.subscribe(node, EventType.gesture, (event) => {
    if (event.type !== EventType.gesture) return
    const index = binding.handles.indexOf(event.recognizer)
    const gesture = current()[index]
    if (gesture) deliver(gesture.handlers, slots[index]!, event)
  })
  return () => {
    unsubscribe()
    unmount()
  }
}

export const Gestures: typeof gestureMethods = Object.freeze({ ...gestureMethods })

export function useGesture(plan?: GesturePlan) {
  return useGesturePlan(plan, mount)
}

// attaches a plan to an element without React; update and dispose follow the element's lifetime
export function attachGesture(element: Element, plan: GesturePlan) {
  return attachGesturePlan(mount, element, plan)
}
