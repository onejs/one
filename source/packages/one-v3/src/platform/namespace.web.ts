import { AppState } from './appState.ts'
import { Contacts } from './contacts/index'
import { Keyboard } from './keyboard.web'
import { Linking } from './linking.web'
import { platform } from './platformName.web'
import { platformServices } from './platformServices'
import { openSettings } from './settingsUnavailable'
import { Zoom } from './zoom/source'

export * from './platformServices'
export * from './adaptive/index'
export type {
  GestureEvent,
  GesturePlan,
  GestureSource,
  GestureWheelEvent,
  PointerBatch,
  WheelPanOptions,
} from './gesturePlan'
export type { MotionStyle, Value } from './valueContract'
export {
  getSystemScheme,
  getUserScheme,
  MetaTheme,
  onUserSchemeChange,
  SchemeProvider,
  setUserScheme,
  useSystemScheme,
  useUserScheme,
} from './color/scheme.web'
export type { Scheme, SchemeSetting, UserScheme } from './color/scheme.web'
export { systemColor } from './color/systemColor'
export { useFonts } from './fonts/index'
export { getImageSize } from './getImageSize'
export {
  useScrollOffset,
  type ScrollOffsetOutputs,
  type ScrollOffsetTarget,
} from './scrollOffset'
export { useKeyboardValues } from './keyboard.web'
export { useNativeState } from './syncNativeState'
export { useWindowSize, useWindowValues, type WindowValues } from './windowSize.ts'
export { style } from '../style/index.ts'

export { useReducedMotion } from './useReducedMotion'

export { Linking, platform }

export const One: Readonly<
  typeof platformServices & {
    platform: typeof platform
    openSettings: typeof openSettings
    AppState: typeof AppState
    Contacts: typeof Contacts
    Keyboard: typeof Keyboard
    Linking: typeof Linking
    Zoom: typeof Zoom
  }
> = /* @__PURE__ */ (() =>
  Object.freeze({
    platform,
    openSettings,
    ...platformServices,
    AppState,
    Contacts,
    Keyboard,
    Linking,
    Zoom,
  }))()
