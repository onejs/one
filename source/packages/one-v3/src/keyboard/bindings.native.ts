import { DeviceEventEmitter } from 'react-native'
import { NitroModules } from 'react-native-nitro-modules'
import OneClippingScrollViewDecoratorView from '../platform/specs/OneClippingScrollViewDecoratorViewNativeComponent.native'
import OneKeyboardBackgroundView from '../platform/specs/OneKeyboardBackgroundViewNativeComponent.native'
import OneKeyboardControllerView, {
  Commands as OneKeyboardControllerViewCommands,
} from '../platform/specs/OneKeyboardControllerViewNativeComponent.native'
import OneKeyboardExtender from '../platform/specs/OneKeyboardExtenderNativeComponent.native'
import OneKeyboardGestureArea from '../platform/specs/OneKeyboardGestureAreaNativeComponent.native'
import OneKeyboardToolbarGroupView from '../platform/specs/OneKeyboardToolbarGroupViewNativeComponent.native'
import OneOverKeyboardView from '../platform/specs/OneOverKeyboardViewNativeComponent.native'
import type { OneKeyboard } from '../platform/specs/OneKeyboard.nitro'
import type {
  FocusedInputEventsModule,
  KeyboardControllerNativeModule,
  KeyboardEventData,
  KeyboardEventsModule,
  WindowDimensionsEventsModule,
} from './typings/index'
import type { EmitterSubscription } from 'react-native'

const native = NitroModules.createHybridObject<OneKeyboard>('OneKeyboard')
const keyboardTypes = {
  default: true,
  'email-address': true,
  numeric: true,
  'phone-pad': true,
  'number-pad': true,
  'decimal-pad': true,
  url: true,
  'ascii-capable': true,
  'numbers-and-punctuation': true,
  'name-phone-pad': true,
  twitter: true,
  'web-search': true,
  'ascii-capable-number-pad': true,
  'visible-password': true,
} satisfies Record<KeyboardEventData['type'], true>

function isKeyboardType(value: string): value is KeyboardEventData['type'] {
  return Object.hasOwn(keyboardTypes, value)
}

// react native's Animated listens for this to resync shadow nodes after a
// keyboard animation that ran natively.
native.addAnimationEndListener((tag) => {
  DeviceEventEmitter.emit('onUserDrivenAnimationEnded', { tags: [tag] })
})

export const KeyboardControllerNative: KeyboardControllerNativeModule = {
  setDefaultMode: () => native.setDefaultMode(),
  setInputMode: (mode) => native.setInputMode(mode),
  preload: () => native.preload(),
  setTranslucent: (translucent) => native.setTranslucent(translucent),
  dismiss: (keepFocus, animated) => native.dismiss(keepFocus, animated),
  setFocusTo: (direction) => native.setFocusTo(direction),
  viewPositionInWindow: (viewTag) => native.viewPositionInWindow(viewTag),
  get keyboardBorderRadius() {
    return native.keyboardBorderRadius
  },
}

// one native subscription per channel while any js listener holds it
function channel<Args extends unknown[]>(
  subscribe: (emit: (...args: Args) => void) => () => void,
) {
  const listeners = new Set<(...args: Args) => void>()
  let stop: (() => void) | undefined
  return (listener: (...args: Args) => void): EmitterSubscription => {
    listeners.add(listener)
    stop ??= subscribe((...args) => {
      for (const each of [...listeners]) each(...args)
    })
    return {
      remove() {
        if (!listeners.delete(listener) || listeners.size) return
        stop?.()
        stop = undefined
      },
    }
  }
}

const keyboard = channel<[string, KeyboardEventData]>((emit) =>
  native.addKeyboardListener((name, event) =>
    emit(name, {
      ...event,
      type: isKeyboardType(event.type) ? event.type : 'default',
      appearance: event.appearance === 'dark' ? 'dark' : 'light',
    }),
  ),
)
const focus = channel<[{ current: number; count: number }]>((emit) =>
  native.addFocusListener(emit),
)
const layoutSync = channel<[]>((emit) => native.addLayoutSyncListener(emit))
const windowResize = channel<[{ width: number; height: number }]>((emit) =>
  native.addWindowResizeListener((width, height) => emit({ width, height })),
)

export const KeyboardEvents: KeyboardEventsModule = {
  addListener: (name, cb) => keyboard((event, data) => event === name && cb(data)),
}

/**
 * This API is not documented, it's for internal usage only (for now), and is a subject to potential breaking changes in future.
 * Use it with cautious.
 */
export const FocusedInputEvents: FocusedInputEventsModule = {
  addListener: (name, cb) =>
    name === 'focusDidSet' ? focus(cb) : layoutSync(() => cb({ current: -1, count: 0 })),
}
export const WindowDimensionsEvents: WindowDimensionsEventsModule = {
  addListener: (_name, cb) => windowResize(cb),
}
export {
  OneKeyboardControllerView as KeyboardControllerView,
  OneKeyboardControllerViewCommands as KeyboardControllerViewCommands,
  OneKeyboardGestureArea as KeyboardGestureArea,
  OneOverKeyboardView as RCTOverKeyboardView,
  OneKeyboardBackgroundView as KeyboardBackgroundView,
  OneKeyboardExtender as RCTKeyboardExtender,
  OneClippingScrollViewDecoratorView as ClippingScrollView,
  OneKeyboardToolbarGroupView as RCTKeyboardToolbarGroupView,
}
