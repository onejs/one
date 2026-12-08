import { useState } from 'react'
import { initialKeyboardEvent, KeyboardState } from './keyboardState'
import type { KeyboardHandler } from './typings/hooks.native'
import type { KeyboardControllerModule } from './typings/module.native'

export { KeyboardState } from './keyboardState'
export { Keyboard } from '../platform/keyboard.web'
export type * from './typings/index'

const noop = () => {}

export const KeyboardController: KeyboardControllerModule = {
  setDefaultMode: noop,
  setInputMode: noop,
  preload: noop,
  setTranslucent: noop,
  setFocusTo: noop,
  dismiss: () => Promise.resolve(),
  isVisible: () => false,
  state: () => initialKeyboardEvent,
}

export function useKeyboardHandler(_handler: KeyboardHandler, _deps?: unknown[]) {
  // browser builds do not emit native keyboard events.
}

type KeyboardValue = {
  value: number
  get(): number
  set(value: number | ((value: number) => number)): void
  modify(modifier?: (value: number) => number, force?: boolean): void
  addListener(id: number, listener: (value: number) => void): void
  removeListener(id: number): void
}

function keyboardValue(value: number): KeyboardValue {
  const listeners = new Map<number, (value: number) => void>()
  function update(next: number, force = false) {
    if (!force && Object.is(value, next)) return
    value = next
    for (const listener of listeners.values()) listener(next)
  }
  return {
    get value() {
      return value
    },
    set value(next) {
      update(next)
    },
    get: () => value,
    set: (next) => update(typeof next === 'function' ? next(value) : next),
    modify: (modifier, force = true) => update(modifier ? modifier(value) : value, force),
    addListener: (id, listener) => {
      listeners.set(id, listener)
    },
    removeListener: (id) => {
      listeners.delete(id)
    },
  }
}

export function useAnimatedKeyboard() {
  const [keyboard] = useState(() => ({
    height: keyboardValue(0),
    state: keyboardValue(KeyboardState.UNKNOWN),
  }))
  return keyboard
}
