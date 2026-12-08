import type { PeachNode, PeachRect } from '../web/coreContract'
import type { DeviceMetrics } from './style-viewport'

export type PlatformConstants = {
  interfaceIdiom: 'phone' | 'pad' | 'tv' | 'carplay' | 'mac' | 'vision' | 'unknown'
  osVersion: string
  systemName: string
  isTesting: boolean
  isRTL: boolean
  forceTouchAvailable: boolean
  isMacCatalyst: boolean
}

export type NativeMeasurement = (PeachRect & { pageX: number; pageY: number }) | null

export type SafeAreaValues = {
  top: string
  right: string
  bottom: string
  left: string
  x: string
  y: string
  width: string
  height: string
}

declare global {
  function __peachCall(op: 'safeAreaValues', node: PeachNode): SafeAreaValues
  function __peachCall(
    op: 'scrollTo',
    node: PeachNode,
    x: number,
    y: number,
    animated: number,
  ): void
  function __peachCall(
    op: 'scrollToEnd',
    node: PeachNode,
    animated: number,
    horizontal: number,
  ): void
  function __peachCall(
    op: 'scrollListToIndex',
    list: PeachNode,
    index: number,
    viewPosition: number,
    viewOffset: number,
    animated: number,
    clampToContent: number,
  ): void
  function __peachCall(
    op: 'scrollInsetAdjustment',
    node: PeachNode,
    adjustment: number,
    alwaysBounceVertical: number,
    tag: number,
    options: string,
    contentNode: PeachNode,
  ): void
  function __peachCall(
    op: 'measure',
    node: PeachNode,
    callback: (frame: NativeMeasurement) => void,
  ): void
  function __peachCall(
    op: 'observeScrollReport',
    node: PeachNode,
    report: import('../web/coreContract').ScrollReportHandler | null,
  ): void
  function __peachCall(op: 'scrollReportInteraction'): boolean
  function __peachCall(op: 'uiMeasure', node: PeachNode): NativeMeasurement
  function __peachCall(
    op: 'uiMeasureLayout',
    node: PeachNode,
    ancestor: PeachNode,
  ): PeachRect | null
  function __peachCall(op: 'bundleURL'): string
  function __peachCall(op: 'installedApp'): {
    version: string | null
    build: string | null
    applicationId: string | null
  }
  function __peachCall(op: 'deviceMetrics'): DeviceMetrics
  function __peachCall(op: 'platformConstants'): PlatformConstants
  function __peachCall(op: 'normalizeBarColor', value: string): number | null
  function __peachCall(
    op: 'reloadApp' | 'keyboardFocus' | 'keyboardDismiss' | 'holdLaunchScreen',
  ): void
  function __peachCall(op: 'hideLaunchScreen', fade: number): void
  function __peachCall(op: 'swiftUIAsyncAction', id: string, result?: string): void
  function __peachCall(
    op: 'virtualKeyboardOverlaysContent',
    enabled: number,
  ): readonly number[]
  function __peachCall(op: 'gestureScrollFind', recognizer: number, axis: 0 | 1): number
  function __peachCall(
    op: 'gestureScrollOffset',
    scrollId: number,
  ): readonly [number, number] | null
  function __peachCall(
    op: 'gestureScrollHold',
    scrollId: number,
    holdX: 0 | 1,
    x: number,
    holdY: 0 | 1,
    y: number,
  ): void
  function __peachCall(op: 'gestureScrollRelease', scrollId: number): void
  function __peachCall(
    op: 'captureElement',
    node: PeachNode,
    hasRect: boolean,
    x: number,
    y: number,
    width: number,
    height: number,
    maxDimension: number,
  ):
    | {
        readonly image: ImageBitmap
        readonly bounds: {
          readonly x: number
          readonly y: number
          readonly width: number
          readonly height: number
        }
      }
    | Promise<{
        readonly image: ImageBitmap
        readonly bounds: {
          readonly x: number
          readonly y: number
          readonly width: number
          readonly height: number
        }
      } | null>
    | null
    | undefined
}
