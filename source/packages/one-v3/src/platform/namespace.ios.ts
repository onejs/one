import { AppState } from './appState.ios'
import { Contacts } from './contacts/index.native'
import { Keyboard } from './keyboard.ios'
import { LanguageModel } from './language-model/host.apple'
import { Linking, openSettings } from './linking.ios'
import { Passkeys } from './passkeys/host'
import { platform } from './platformName.ios'
import { platformServices } from './platformServices'
import { Zoom } from './zoom/reactNativeSource.native'
export {
  useSizeClass,
  getSizeClass,
  useHinge,
  getHinge,
  onHingeChange,
  useReservedRegions,
  useReservedRegionsReady,
  useWindowSegments,
  useSpanning,
} from './adaptive/index.native'
export type * from './adaptive/types'
export { useFonts } from './fonts/index.native'
export * from './platformServices'
export { useNativeState } from './syncNativeState'

export const One = /* @__PURE__ */ Object.freeze({
  platform,
  openSettings,
  AppState,
  ...platformServices,
  LanguageModel,
  Passkeys,
  Contacts,
  Keyboard,
  Linking,
  Zoom,
})

export { platform }

export type {
  GestureEvent,
  GesturePlan,
  GestureSource,
  GestureWheelEvent,
  PointerBatch,
  WheelPanOptions,
} from './gestures.native'
export type { MotionStyle, Value } from './valueNamespace'
