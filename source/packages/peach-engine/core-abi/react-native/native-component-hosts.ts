import { NativeMenu } from '@one/runtime/ios/native-menu'
import {
  NativeSafeAreaProvider,
  NativeSafeAreaView,
  SafeAreaContextProvider,
} from '@one/runtime/ios/native-safe-area'
import {
  NativeSheet as UIKitSheet,
  NativeSheetContent,
} from '@one/runtime/ios/native-sheet'
import { RNSSplitHost, RNSSplitScreen } from '@one/runtime/ios/native-split-view'
import { swiftControl as swiftUIHost } from '@one/runtime/ios/native-swift-ui'
import { NativeSwiftView } from '@one/runtime/ios/native-swift-view'
import { registerTabsHost, RNSTabsScreenIOS } from '@one/runtime/ios/native-tabs'
import {
  NativeMenuAction as UIKitMenuAction,
  NativeToolbarHost as UIKitToolbarHost,
  NativeToolbarItem as UIKitToolbarItem,
} from '@one/runtime/ios/native-toolbar'
import {
  NativeZoomAlignment,
  NativeZoomEnabler,
  NativeZoomSource,
} from '@one/runtime/ios/native-zoom'
import {
  reactNativeBarAppearance,
  withReactNativeBarAppearance,
} from '@one/runtime/ios/react-native-bar-appearance'
import { OverlayPortal, OverlayPortalHost } from '@one/runtime/native/overlay-portal'
import { NativeImage } from '@one/runtime/react-native/native-image'
import { NativePortal, NativePortalHost } from '@one/runtime/react-native/native-portal'
import { NativeText } from '@one/runtime/react-native/native-text'
import { NativeView } from '@one/runtime/react-native/native-view'
import { NativeActivityIndicator } from '../ios/native-activity-indicator'
import { NativeMask, NativeBlur, NativeEdgeFade } from '../ios/native-effects'
import { NativeInputAccessory } from '../ios/native-input-accessory'
import { nativeKeyboardViews } from '../ios/native-keyboard-views'
import { NativeModal } from '../ios/native-modal'
import { NativeCamera, NativePictureInPicture } from '../ios/native-one-hosts'
import { NativeRefreshControl } from '../ios/native-refresh-control'
import { NativeScrollScope } from '../ios/native-scroll-scope'
import { NativeSwipeActions as UIKitSwipeActions } from '../ios/native-swipe-actions'
import { NativePager } from '../native/pager'
import { NativeLinearGradient } from '../vector/native-linear-gradient'
import { NativeContextMenuView, NativeContextMenuButton } from './context-menu'
import {
  getRegisteredNativeComponentHost,
  registerNativeComponentHost,
} from './native-component-host-registry'
import { NativeTextInput } from './text-input'
import type { TabsHostProps } from '@one/runtime/ios/nativeTabsContract'
import type { ElementType } from 'react'

export { registerNativeComponentHost }

declare module 'react' {
  namespace JSX {
    interface IntrinsicElements {
      'RNSTabsHostIOS:react-native': TabsHostProps
    }
  }
}

const RNSTabsHostIOS = 'RNSTabsHostIOS:react-native'
registerTabsHost(RNSTabsHostIOS, reactNativeBarAppearance)
const NativeMenuAction = withReactNativeBarAppearance(UIKitMenuAction)
const NativeToolbarHost = withReactNativeBarAppearance(UIKitToolbarHost)
const NativeToolbarItem = withReactNativeBarAppearance(UIKitToolbarItem)
const NativeSheet = withReactNativeBarAppearance(UIKitSheet)
const NativeSwipeActions = withReactNativeBarAppearance(UIKitSwipeActions)

const swiftControls = new Map<string, ElementType>()
function swiftControl(name: string) {
  let control = swiftControls.get(name)
  if (!control) {
    const host = swiftUIHost(name)
    if (!host) return
    control = withReactNativeBarAppearance(host)
    swiftControls.set(name, control)
  }
  return control
}

function coreView(name: string) {
  if (name === 'RCTView') return () => NativeView
  if (name === 'RCTText' || name === 'RCTVirtualText' || name === 'RCTSelectableText')
    return () => NativeText
  return null
}

export function supportedNativeComponent(name: string) {
  const registered = getRegisteredNativeComponentHost(name)
  if (registered) return registered
  const view = coreView(name)
  if (view) return view()
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    (name === 'VirtualView' || name === 'VirtualViewExperimental')
  ) {
    const {
      NativeVirtualView,
    }: typeof import('../ios/native-virtual-view') = require('../ios/native-virtual-view')
    return NativeVirtualView
  }
  if (name === 'RNIContextMenuView') return NativeContextMenuView
  if (name === 'RNIContextMenuButton') return NativeContextMenuButton
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    name === 'OneNativeComposeNode'
  ) {
    const {
      NativeComposeNode,
    }: typeof import('@one/runtime/android/compose-node') = require('@one/runtime/android/compose-node')
    return NativeComposeNode
  }
  if (
    (process.env.VXRN_PLATFORM === 'android' || process.env.VXRN_PLATFORM === 'ios') &&
    name === 'OneNativeReservedRegionsProvider'
  ) {
    const {
      NativeReservedRegionsProvider,
    }: typeof import('../native/reserved-regions') = require('../native/reserved-regions')
    return NativeReservedRegionsProvider
  }
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    name === 'MenuView'
  ) {
    const {
      NativeMenuView,
    }: typeof import('../android/menu-view') = require('../android/menu-view')
    return NativeMenuView
  }
  // One's SwiftUI gradient where the host links it; the Mac host draws it in the core
  if (name === 'OneNativeLinearGradient')
    return swiftControl(name) ?? NativeLinearGradient
  if (name === 'OneNativeSwipeable') return NativeSwipeActions
  if (name === 'OneZoomEnabler') return NativeZoomEnabler
  if (name === 'OneZoomSource') return NativeZoomSource
  if (name === 'OneZoomAlignment') return NativeZoomAlignment
  if (nativeKeyboardViews.has(name)) return nativeKeyboardViews.get(name)!
  if (name === 'OneSwiftHost') return NativeSwiftView
  if (process.env.PEACH_BROWSER_HOST !== '1' && name === 'RNCWebView') {
    if (process.env.VXRN_PLATFORM !== 'android') {
      const {
        NativeWebView,
      }: typeof import('../ios/native-webview') = require('../ios/native-webview')
      return NativeWebView
    }
    const {
      AndroidWebView,
    }: typeof import('../android/web-view') = require('../android/web-view')
    return AndroidWebView
  }
  if (name === 'RNSScrollViewMarker') return NativeScrollScope
  if (name === 'PullToRefreshView') return NativeRefreshControl
  if (
    process.env.VXRN_PLATFORM === 'ios' &&
    (name === 'ModalHostView' || name === 'RCTModalHostView')
  ) {
    return NativeModal
  }
  if (name === 'RCTImageView') return NativeImage
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    name === 'AndroidSwipeRefreshLayout'
  ) {
    const {
      NativeRefreshControl,
    }: typeof import('../android/refresh-control') = require('../android/refresh-control')
    return NativeRefreshControl
  }
  if (process.env.PEACH_BROWSER_HOST !== '1' && process.env.VXRN_PLATFORM === 'macos') {
    if (name === 'OneMacImage') {
      const {
        NativeSystemImage,
      }: typeof import('./mac-system-image') = require('./mac-system-image')
      return NativeSystemImage
    }
    if (
      name === 'OneMacButton' ||
      name === 'OneMacSegmentedControl' ||
      name === 'OneMacPopUpButton' ||
      name === 'OneMacToggle'
    ) {
      const macControls: typeof import('@one/runtime/macos/controls') = require('@one/runtime/macos/controls')
      if (name === 'OneMacButton') return macControls.NativeMacButton
      if (name === 'OneMacSegmentedControl') return macControls.NativeMacSegmentedControl
      if (name === 'OneMacPopUpButton') return macControls.NativeMacPopUpButton
      return macControls.NativeMacToggle
    }
  }
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    name === 'AndroidProgressBar'
  ) {
    const {
      NativeProgressBar,
    }: typeof import('../android/progress-bar') = require('../android/progress-bar')
    return NativeProgressBar
  }
  if (name === 'ActivityIndicatorView' || name === 'RCTActivityIndicatorView')
    return NativeActivityIndicator
  if (
    name === 'RCTSinglelineTextInputView' ||
    name === 'RCTMultilineTextInputView' ||
    (process.env.VXRN_PLATFORM === 'android' && name === 'AndroidTextInput')
  )
    return NativeTextInput
  if (name === 'InputAccessory' || name === 'RCTInputAccessoryView')
    return NativeInputAccessory
  if (name === 'OneNativePortalView') return NativePortal
  if (name === 'OneNativePortalHostView') return NativePortalHost
  if (name === 'PortalHostView') return OverlayPortalHost
  if (name === 'PortalView') return OverlayPortal
  if (name === 'OneNativeMenu') return NativeMenu
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    name === 'OneNativeMenuTrigger'
  ) {
    const {
      NativeMenuTrigger,
    }: typeof import('../android/react-native-menu-trigger') = require('../android/react-native-menu-trigger')
    return NativeMenuTrigger
  }
  if (name === 'OneNativeCamera') return NativeCamera
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    name === 'OneNativeVideoPlayer'
  ) {
    const {
      AndroidVideoPlayer,
    }: typeof import('../android/video-player') = require('../android/video-player')
    return AndroidVideoPlayer
  }
  if (name === 'OneNativePager' || name === 'RNCViewPager') return NativePager
  if (name === 'OneNativePictureInPicture') return NativePictureInPicture
  if (name === 'OneToolbarHost') return NativeToolbarHost
  if (name === 'OneToolbarItem') return NativeToolbarItem
  if (name === 'OneMenuAction') return NativeMenuAction
  if (name === 'OneNativeSheet') return NativeSheet
  if (name === 'OneNativeSheetContent') return NativeSheetContent
  if (name === 'OneNativeSafeAreaProvider') return NativeSafeAreaProvider
  if (name === 'SafeAreaView' || name === 'RCTSafeAreaView') return NativeSafeAreaView
  if (name === 'RNCSafeAreaProvider') return SafeAreaContextProvider
  if (name === 'RNSTabsHostIOS') return RNSTabsHostIOS
  if (name === 'RNSTabsScreenIOS') return RNSTabsScreenIOS
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    process.env.VXRN_PLATFORM === 'android' &&
    (name === 'RNSTabsHostAndroid' || name === 'RNSTabsScreenAndroid')
  ) {
    const {
      RNSTabsHostAndroid,
      RNSTabsScreenAndroid,
    }: typeof import('./android-native-tabs') = require('./android-native-tabs')
    return name === 'RNSTabsHostAndroid' ? RNSTabsHostAndroid : RNSTabsScreenAndroid
  }
  if (name === 'RNSSplitHost') return RNSSplitHost
  if (name === 'RNSSplitScreen') return RNSSplitScreen
  if (name === 'OneNativeMask') return NativeMask
  if (name === 'OneNativeBlur') return NativeBlur
  if (name === 'OneNativeEdgeFade') return NativeEdgeFade
  if (
    process.env.PEACH_BROWSER_HOST !== '1' &&
    (name === 'EnrichedMarkdownText' || name === 'EnrichedMarkdown')
  ) {
    const {
      NativeMarkdown,
    }: typeof import('@one/runtime/ios/native-markdown') = require('@one/runtime/ios/native-markdown')
    return NativeMarkdown
  }
  return swiftControl(name) ?? null
}
