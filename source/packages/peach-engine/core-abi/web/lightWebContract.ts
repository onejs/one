import type { GestureState } from '@one/runtime/web/coreContract'

export interface LightWebProbe {
  tier: 1 | 2 | 3
  size: { width: number; height: number }
  // runs one tick and returns the app's state (the gesture app's events since the last read)
  tick(): number[]
  // the gesture app sets the state of its recognizer at that index, then runs one tick
  // and returns its events
  gestureState(index: number, state: GestureState, pointers?: number): number[]
  // runs one tick and returns the app's image state
  images(): number[]
  // runs one tick at the time, and returns the image app's load count
  at(timeMs: number): number
  // runs one tick at the list app's last count spring anchor plus offsetMs
  spring(offsetMs: number): void
}

declare global {
  var lightWeb: LightWebProbe
}
