import { AppState } from '../platform/desktopServices'
import { linuxServices } from './linuxPlatform'

export * from './appShared.desktop'
export { useWindowSize } from '../platform/windowSize.linux'
export { onLinuxDesktopEvent } from '@one/runtime/linux/desktop-events'
export * from '../desktop/index'
export type { GesturePlan } from '../platform/gestures.native'
export type { MotionStyle, Value } from '../platform/valueNamespace'
export type { SFSymbolName } from '../platform/types'

export const platform = 'linux'
export const One = /* @__PURE__ */ Object.freeze({ platform, ...linuxServices, AppState })
