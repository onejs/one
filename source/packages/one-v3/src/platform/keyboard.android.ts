import {
  dispatchKeyboardEvent,
  listenKeyboardEvent,
} from '@one/runtime/ios/keyboard-events'
import { KeyboardGestureArea } from './KeyboardGestureArea.android'
import type {
  KeyboardEvent,
  KeyboardEventName,
  KeyboardEventListener,
} from './keyboardEventTypes'

declare global {
  function __peachCall(op: 'androidKeyboardFocus', refocus: boolean): void
  function __peachCall(
    op: 'setAndroidKeyboardListener',
    listener: (name: KeyboardEventName, event: KeyboardEvent) => void,
  ): void
}

let listening = false

export const Keyboard = Object.freeze({
  GestureArea: KeyboardGestureArea,
  dismiss() {
    __peachCall('androidKeyboardFocus', false)
  },
  refocus() {
    __peachCall('androidKeyboardFocus', true)
  },
  onEvent(name: KeyboardEventName, receive: KeyboardEventListener) {
    if (!listening) {
      __peachCall('setAndroidKeyboardListener', dispatchKeyboardEvent)
      listening = true
    }
    return listenKeyboardEvent(name, receive)
  },
})
