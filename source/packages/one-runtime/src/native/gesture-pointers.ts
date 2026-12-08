import { valueBackend } from '../value/transport'
import { PointerPhase, type PeachCore, type PeachRecognizer } from '../web/coreContract'
import { flushSyncWork, runWithDiscreteEventPriority } from '../web/react-client'
import type { GesturePointer } from '../../../one-v3/src/platform/gesture/gestureContract'

type PointerListener = (phase: PointerPhase, points: readonly GesturePointer[]) => void

const listeners = new Map<PeachRecognizer, PointerListener>()

declare global {
  var peachFlushContentPress: () => void
}

// the core reports every pointer batch to each candidate recognizer; one owner
// per recognizer handle receives it.
globalThis.peachGesturePointer = (handle, phase, points, contentTouch) => {
  const receive = listeners.get(Number(handle))
  if (!receive) return
  if (contentTouch && phase === PointerPhase.down)
    runWithDiscreteEventPriority(() => receive(phase, points))
  else receive(phase, points)
}

globalThis.peachFlushContentPress = flushSyncWork

export function onGesturePointers(
  core: PeachCore,
  handle: PeachRecognizer,
  listener: PointerListener,
  beforeStart = false,
) {
  const backend = valueBackend(core)
  backend.observeGesturePointers(handle, beforeStart ? 2 : 1)
  listeners.set(handle, listener)
  return () => {
    if (listeners.get(handle) !== listener) return
    listeners.delete(handle)
    backend.observeGesturePointers(handle, 0)
  }
}
