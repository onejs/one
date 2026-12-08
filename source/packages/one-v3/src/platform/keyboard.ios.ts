import { onKeyboardEvent } from '@one/runtime/ios/keyboard-events'
import type { KeyboardEventName, KeyboardEventListener } from './keyboardEventTypes'
import type {} from '@one/runtime/native/hostCallContract'

function dismissKeyboard() {
  __peachCall('keyboardDismiss')
}

function refocusKeyboard() {
  __peachCall('keyboardFocus')
}

const onEvent: (name: KeyboardEventName, receive: KeyboardEventListener) => () => void =
  onKeyboardEvent

export const Keyboard = Object.freeze({
  dismiss: dismissKeyboard,
  refocus: refocusKeyboard,
  onEvent,
})
