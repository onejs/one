import type {
  NativeTabGroupOptions,
  NativeTabPlacement,
  TabBarBlurEffect,
  TabBarSystemItem,
} from '../../../one-v3/src/router/nativeTabTypes'
import type { BarImageSource } from '../../../one-v3/src/router/uikitStackTypes'
import type {
  ColorValue as OneColorValue,
  ViewProps,
} from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'
import type { BarAppearance } from './bar-appearance'
import type { ContainerEvent } from './native-container'
import type { Key, ReactNode, Ref } from 'react'

// the props of react-native-screens' ios tabs host and screen, and One's tab icon part
export type Payload = ContainerEvent['payload']
export type Handler = (event: { nativeEvent: Payload }) => void
export type ScreenEvents =
  | 'onWillAppear'
  | 'onDidAppear'
  | 'onWillDisappear'
  | 'onDidDisappear'
export type HostEvents =
  | 'onTabSelected'
  | 'onTabSelectionRejected'
  | 'onTabSelectionPrevented'
  | 'onMoreTabSelected'
  | 'onTabAccessoryEnvironment'
  | 'onTabBarHeight'
export type ColorValue = OneColorValue | (symbol & { __NativeColorValue__: string })
export type ProcessedColor = ReturnType<BarAppearance['processColor']>
export type ItemState = {
  tabBarItemTitleFontFamily?: string
  tabBarItemTitleFontSize?: number
  tabBarItemTitleFontWeight?: string
  tabBarItemTitleFontStyle?: string
  tabBarItemTitleFontColor?: ProcessedColor
  tabBarItemTitlePositionAdjustment?: { horizontal?: number; vertical?: number }
  tabBarItemIconColor?: ProcessedColor
  tabBarItemBadgeBackgroundColor?: ProcessedColor
  tabBarItemBadgeTextColor?: ProcessedColor
}
export type ItemAppearance = {
  normal?: ItemState
  selected?: ItemState
  focused?: ItemState
  disabled?: ItemState
}
export type TabAppearance = {
  stacked?: ItemAppearance
  inline?: ItemAppearance
  compactInline?: ItemAppearance
  tabBarBackgroundColor?: ProcessedColor
  tabBarShadowColor?: ProcessedColor
  tabBarBlurEffect?: TabBarBlurEffect
}
export type Screen = Pick<ViewProps, 'style' | 'pointerEvents' | 'collapsable'> & {
  [K in ScreenEvents]?: Handler
} & {
  screenKey: string
  preventNativeSelection?: boolean
  title?: string | null
  badgeValue?: string
  orientation?:
    | 'inherit'
    | 'all'
    | 'allButUpsideDown'
    | 'portrait'
    | 'portraitUp'
    | 'portraitDown'
    | 'landscape'
    | 'landscapeLeft'
    | 'landscapeRight'
  tabBarItemTestID?: string
  tabBarItemAccessibilityLabel?: string
  specialEffects?: {
    repeatedTabSelection?: { popToRoot?: boolean; scrollToTop?: boolean }
  }
  isTitleUndefined?: boolean
  systemItem?: TabBarSystemItem
  tabRole?: 'none' | 'search'
  group?: NativeTabGroupOptions
  placement?: NativeTabPlacement
  allowsHiding?: boolean
  automaticallyActivatesSearch?: boolean
  tabBarHidden?: boolean
  tabBarHiddenAnimationEnabled?: boolean
  tabBarHiddenTransition?: 'system' | 'attached'
  hasBottomAccessory?: boolean
  standardAppearance?: TabAppearance
  scrollEdgeAppearance?: TabAppearance
  iconType?: 'image' | 'sfSymbol' | 'xcasset'
  iconImageRenderingMode?: 'default' | 'template' | 'original'
  iconSymbolRenderingMode?: 'default' | 'monochrome' | 'original'
  iconImageSource?: BarImageSource
  iconResourceName?: string
  selectedIconType?: Screen['iconType']
  selectedIconImageRenderingMode?: Screen['iconImageRenderingMode']
  selectedIconSymbolRenderingMode?: Screen['iconSymbolRenderingMode']
  selectedIconImageSource?: BarImageSource
  selectedIconResourceName?: string
  overrideScrollViewContentInsetAdjustmentBehavior?: boolean
  userInterfaceStyle?: 'unspecified' | 'light' | 'dark'
}
export type Host = Pick<ViewProps, 'style'> & { [K in HostEvents]?: Handler } & {
  children?: ReactNode
  navStateRequest: { selectedScreenKey: string; baseProvenance: number }
  rejectStaleNavStateUpdates?: boolean
  tabBarHidden?: boolean
  nativeContainerBackgroundColor?: ColorValue
  colorScheme?: 'inherit' | 'light' | 'dark'
  layoutDirection?: 'inherit' | 'ltr' | 'rtl'
  tabBarHiddenAnimationEnabled?: boolean
  tabBarTintColor?: ColorValue
  tabBarMinimizeBehavior?: 'automatic' | 'never' | 'onScrollDown' | 'onScrollUp'
  tabBarControllerMode?: 'automatic' | 'tabBar' | 'tabSidebar'
  tabBarSidebarPreferredPlacement?: 'automatic' | 'sidebar' | 'tabBar'
  bottomAccessoryHidden?: boolean
  prominentScreenKey?: string
  transitioningDelegate?: string
  customizationIdentifier?: string
  compactTabIdentifiers?: readonly string[]
  nativeDefaults?: boolean
}

export type TabsHostProps = Host & { ref?: Ref<PeachInstance>; key?: Key }
// a screen's icon drawn by react, which the tab bar renders to a template image
export type TabIcon = {
  screenKey: string
  selected: boolean
  size: number
  children?: ReactNode
}

declare module 'react' {
  namespace JSX {
    interface IntrinsicElements {
      RNSTabsHostIOS: TabsHostProps
      RNSTabsScreenIOS: Screen & { children?: ReactNode; key?: Key }
      OneTabIcon: TabIcon & { key?: Key }
      OneTabBar: { children?: ReactNode; key?: Key }
    }
  }
}
