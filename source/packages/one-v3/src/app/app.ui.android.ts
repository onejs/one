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
export { ErrorBoundary } from '../router/ErrorBoundary.web'
export * from '../router/hooks'
export { Link, Redirect, useLinkTo, type LinkProps } from '../router/Link'
export { href } from '../router/routeTypes'
export {
  NamedSlot,
  Slot,
  closeIntercept,
  router,
  routerStore,
  useIsFocused,
  useIsRestored,
  useNavigationContainerRef,
} from '../router/routeContext'
export { useLoader, useLoaderState } from '../router/loaders'
export {
  useSafeAreaCornerRadius,
  useSafeAreaFrame,
  useSafeAreaInsets,
} from '../router/safeArea'
export { Presentations } from '../router/Presentations'
export { Stack, Protected, type StackScreenOptions } from '../router/Stack'
export { NativeTabs, Tabs } from '../router/Tabs'
export { Split } from '../router/Split'
export { InactiveBoundary, useInactive } from '../router/inactive'
export { useHeaderHeight } from '@one/runtime/ios/stack-header-contexts'
export {
  clearWarmState,
  configureWarmState,
  flushWarmState,
  getHydratedWarmState,
  hydrateWarmInitialLoad,
  isWarmRoutePreloadPending,
  registerWarmStateSource,
  scheduleWarmStatePersist,
  waitForWarmRoutePreload,
  type WarmStateEnvelope,
  type WarmStateSource,
  type WarmStateStorage,
} from '../router/warmState'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { ErrorBoundaryProps } from '../router/routeModules'
export type { Href, OneRouter } from '../router/routeTypes'
export type { Endpoint } from '../router/routeUtilities'
export type { Middleware } from '../router/requestHelpers'
export type { ScrollEvent, ScrollHandle } from '../platform/Scroll'
export type { MotionStyle, Value } from '../platform/valueNamespace'
export type * from '../platform/publicTypes'

export const One = /* @__PURE__ */ Object.freeze({
  platform: 'android',
  ...androidServices,
  AppState,
})

export const { platform } = One
