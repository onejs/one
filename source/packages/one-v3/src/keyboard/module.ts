import { KeyboardControllerNative, KeyboardEvents } from './bindings.native'
import { initialKeyboardEvent } from './keyboardState'
import type { DismissOptions, KeyboardControllerModule } from './typings/index'

let isClosed = true
let lastState = initialKeyboardEvent

KeyboardEvents.addListener('keyboardDidHide', (e) => {
  isClosed = true
  lastState = e
})

KeyboardEvents.addListener('keyboardWillShow', (e) => {
  isClosed = false
  lastState = e
})

const dismiss = async (options?: Partial<DismissOptions>): Promise<void> => {
  const keepFocus = options?.keepFocus ?? false
  const animated = options?.animated ?? true

  return new Promise((resolve) => {
    if (isClosed) {
      if (!keepFocus) {
        KeyboardControllerNative.dismiss(keepFocus, animated)
      }
      resolve()

      return
    }

    const subscription = KeyboardEvents.addListener('keyboardDidHide', () => {
      resolve(undefined)
      subscription.remove()
    })

    KeyboardControllerNative.dismiss(keepFocus, animated)
  })
}
const isVisible = () => !isClosed
const state = () => lastState

/**
 * KeyboardController module. Helps to perform imperative actions/checks with keyboard.
 */
export const KeyboardController: KeyboardControllerModule = {
  setDefaultMode: KeyboardControllerNative.setDefaultMode,
  setInputMode: KeyboardControllerNative.setInputMode,
  setFocusTo: KeyboardControllerNative.setFocusTo,
  preload: KeyboardControllerNative.preload,
  setTranslucent: KeyboardControllerNative.setTranslucent,
  dismiss,
  isVisible,
  state,
}
