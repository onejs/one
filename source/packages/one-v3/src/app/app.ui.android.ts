import { AppState } from '../platform/appState.android'
import { androidServices } from './androidPlatform'
export * from './appShared.native'
export * from './androidPlatform'
export { getImageSize } from '@one/runtime/android/image-loader'
export type {
  GestureEvent,
  GesturePlan,
  GestureSource,
  GestureWheelEvent,
  PointerBatch,
  WheelPanOptions,
} from '../platform/gestures.native'
export { systemColor } from '../platform/color/systemColor'
export { useWindowSize } from '../platform/windowSize.native'
export { style } from '../style'
export * from '../router/index'
export { route, type ValidationResult } from '../router/index'
export { ErrorBoundary } from '../router/ErrorBoundary.web'
export { useHeaderHeight, useTabBarHeight } from '@one/runtime/ios/stack-header-contexts'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { ScrollEvent, ScrollHandle } from '../platform/Scroll'
export type { MotionStyle, Value } from '../platform/valueNamespace'
export type * from '../platform/publicTypes'

export const One = /* @__PURE__ */ Object.freeze({
  platform: 'android',
  ...androidServices,
  AppState,
})

export const { platform } = One
