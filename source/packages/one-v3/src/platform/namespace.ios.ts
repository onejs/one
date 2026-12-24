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
export {
  useAudioPlayer,
  useAudioPlayerStatus,
  useAudioSampleListener,
} from './audio/hooks'
export {
  useBatteryLevel,
  useBatteryState,
  useLowPowerMode,
  usePowerState,
} from './battery/index'
export { AESEncryptionKey, AESSealedData } from './crypto/index'
export { useKeepAwake } from './keep-awake/index'
export { useCalendars, useLocales } from './localization/index'
export { useNetworkState } from './network/index'
export { usePreventScreenCapture } from './screen-capture/index'
export { openShare } from './open/index'
export { useNativeState } from './syncNativeState'
export * as One from './oneNamespace.ios'
export { platform } from './platformName.ios'

export type {
  GestureEvent,
  GesturePlan,
  GestureSource,
  GestureWheelEvent,
  PointerBatch,
  WheelPanOptions,
} from './gestures.native'
export type { MotionStyle, Value } from './valueNamespace'
