import type { KeyboardEventData } from './typings/module.native'

export const KeyboardState = {
  UNKNOWN: 0,
  OPENING: 1,
  OPEN: 2,
  CLOSING: 3,
  CLOSED: 4,
}

export const initialKeyboardEvent: KeyboardEventData = {
  height: 0,
  duration: 0,
  timestamp: Date.now(),
  target: -1,
  type: 'default',
  appearance: 'light',
}
