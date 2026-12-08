import { listenKeyboardEvent } from '@one/runtime/ios/keyboard-events'
import { focusedDOMInput, type PeachInstance } from '@one/runtime/web/react-client'

let dismissed: WeakRef<PeachInstance> | undefined

function dismiss() {
  const input = focusedDOMInput()
  if (!input) return
  dismissed = new WeakRef(input)
  input.blur()
}

function refocus() {
  const input = dismissed?.deref()
  if (input?.isConnected) input.focus()
}

export const Keyboard = Object.freeze({
  dismiss,
  refocus,
  onEvent: listenKeyboardEvent,
})
