import { AppState } from '../platform/appState.native'
import { androidServices } from './androidPlatform'

export * from '../router/nativeRoot.android'
export { route, type ValidationResult } from '../router/index'
export * from './appShared.native'
export * from './androidPlatform'
export { getImageSize } from '@one/runtime/android/image-loader'
export { systemColor } from '../platform/color/systemColor'
export { style } from '../style'
export { useWindowSize } from '../platform/windowSize.native'
export { ErrorBoundary } from '../router/ErrorBoundary.native'
export { createApp } from '../router/nativeEntry.android'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { SFSymbolName } from '../platform/types'
export type * from '../platform/publicTypes'

export const One = Object.freeze({
  platform: 'android',
  ...androidServices,
  AppState,
})

export const { platform } = One
