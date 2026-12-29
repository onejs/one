import { createElement, type ComponentType, type ReactNode } from 'react'
import type {
  ColorValue,
  StyleProp,
  TextStyle,
  ViewStyle,
} from '../style/nativeStyleTypes'
import type {
  NativeTabGroupOptions,
  NativeTabPlacement,
  TabBarBlurEffect,
  TabBarSystemItem,
} from './nativeTabTypes'
import type { Href } from './routeTypes'
import type { ScreenHeader } from './Stack'
import type { BarImageSource, UIKitStackOptions } from './uikitStackTypes'

// what the iOS tab's own stack shows in its root screen's header
export const tabHeaderOptionKeys = [
  'title',
  'header',
  'headerTitle',
  'headerSubtitle',
  'headerBackground',
  'headerTitleStyle',
  'headerTitleAlign',
  'headerLargeTitleEnabled',
  'headerLargeTitleStyle',
  'headerLargeStyle',
  'headerLargeTitleShadowVisible',
  'headerLeft',
  'headerRight',
  'headerShown',
  'headerTintColor',
  'headerStyle',
  'headerTransparent',
  'headerBlurEffect',
  'headerShadowVisible',
  'headerBackTitle',
  'headerBackIcon',
  'headerBackTitleStyle',
  'headerBackVisible',
  'headerBackButtonMenuEnabled',
  'headerBackButtonDisplayMode',
  'headerNavigationItemStyle',
  'headerMinimizationBehavior',
  'headerRestorationBehavior',
  'safeAreaAdjustment',
  'headerLeftBackgroundVisible',
  'headerRightBackgroundVisible',
  'unstable_headerInsets',
  'scrollEdgeEffects',
  'unstable_headerLeftItems',
  'unstable_headerRightItems',
  'headerSearchBarOptions',
] as const satisfies readonly (keyof UIKitStackOptions | 'header')[]

// the stack options the iOS tab's own stack takes from the tab for its root screen
export const autoTabStackOptionKeys = [
  ...tabHeaderOptionKeys,
  'contentStyle',
  'inactive',
  'statusBarStyle',
  'statusBarHidden',
  'statusBarAnimation',
  'autoHideHomeIndicator',
  'orientation',
  'keyboardHandlingEnabled',
] as const satisfies readonly (keyof UIKitStackOptions | 'header')[]

type TabStackOptionKey = Exclude<(typeof autoTabStackOptionKeys)[number], 'header'>

/** The options of a `Tabs` or `NativeTabs` screen: the tab's own, and the stack options its root screen takes on iOS. */
export interface TabsScreenOptions extends Pick<UIKitStackOptions, TabStackOptionKey> {
  header?: ScreenHeader<TabsScreenOptions>
  tabBarActiveTintColor?: ColorValue
  tabBarInactiveTintColor?: ColorValue
  /** Android. The color of the pill behind the selected tab's icon. */
  tabBarActiveIndicatorColor?: ColorValue
  tabBarItemLabelVisibilityMode?: 'auto' | 'selected' | 'labeled' | 'unlabeled'
  tabBarLabelStyle?: Pick<
    TextStyle,
    'color' | 'fontFamily' | 'fontSize' | 'fontStyle' | 'fontWeight'
  >
  tabBarLabelPositionAdjustment?: Partial<
    Record<
      'stacked' | 'inline' | 'compactInline',
      { horizontal?: number; vertical?: number }
    >
  >
  tabBarBadgeStyle?: { backgroundColor?: ColorValue; color?: ColorValue }
  tabBarStyle?: {
    backgroundColor?: ColorValue
    shadowColor?: ColorValue
    display?: 'flex' | 'none'
  }
  tabBarHidden?: boolean
  tabBarHiddenAnimationEnabled?: boolean
  /**
   * iOS. How a bar hidden by a pushed `hidesBottomBarWhenPushed` screen returns as that screen pops.
   * `'system'` (default) shows it over both screens as the pop starts, as iOS 26 does; `'attached'`
   * slides it in with the revealed screen, under the leaving one.
   */
  tabBarHiddenTransition?: 'system' | 'attached'
  tabBarScrollEdgeAppearance?: {
    backgroundColor?: ColorValue
    shadowColor?: ColorValue
    blurEffect?: TabBarBlurEffect
  } | null
  tabBarBlurEffect?: TabBarBlurEffect
  tabBarMinimizeBehavior?: 'automatic' | 'none' | 'onScrollDown' | 'onScrollUp'
  tabBarRepeatedPressBehavior?: { popToTop?: boolean; scrollToTop?: boolean }
  tabBarControllerMode?: 'auto' | 'tabBar' | 'tabSidebar'
  tabBarSidebarPreferredPlacement?: 'auto' | 'sidebar' | 'tabBar'
  tabBarBottomAccessory?: (environment: 'regular' | 'inline') => ReactNode
  lazy?: boolean
  popToTopOnBlur?: boolean
  tabBarRole?: 'prominent' | 'search'
  tabBarSearchAutoFocus?: boolean
  tabGroup?: NativeTabGroupOptions
  tabCustomizationIdentifier?: string
  tabBarItemPlacement?: NativeTabPlacement
  tabBarItemAllowsHiding?: boolean
  tabBarSelectionEnabled?: boolean
  /** Pushes this href when the tab is pressed; the tab never selects and needs no route file. */
  action?: Href
  /** `null` leaves the screen out of the tab bar; a string sends the tab to that href instead of the screen's route. */
  href?: Extract<Href, string> | null
  tabBarSystemItem?: TabBarSystemItem
  tabBarVisibilityAnimationEnabled?: boolean
  sceneStyle?: StyleProp<ViewStyle>
  tabBarIcon?: TabBarIcon
  tabBarLabel?: string
  tabBarBadge?: string | number
  tabBarAccessibilityLabel?: string
  tabBarButtonTestID?: string
}

type ResolvedTabIcon =
  | {
      type: 'image'
      source: BarImageSource
      imageMode: 'original' | 'template'
      name?: never
      mode?: never
    }
  | {
      type: 'sfSymbol' | 'xcasset'
      name: string
      mode: 'default' | 'monochrome' | 'original'
      source?: never
      imageMode?: never
    }

export type TabIconProps = { color: ColorValue; size: number; focused: boolean }

// an image tabBarIcon names: an image source, or an SF Symbol or asset catalog name
export type TabIconDescriptor =
  | {
      type: 'image'
      source: BarImageSource | BarImageSource[]
      // false draws the image in its own colors
      tinted?: boolean
    }
  | {
      type: 'sfSymbol' | 'xcasset'
      name: string
      renderingMode?: 'monochrome' | 'multicolor' | 'hierarchical' | 'palette'
    }

export type TabBarIcon =
  | TabIconDescriptor
  | ComponentType<TabIconProps>
  | ((props: TabIconProps) => ReactNode | TabIconDescriptor)

const wrappedComponents = new Set([
  Symbol.for('react.memo'),
  Symbol.for('react.forward_ref'),
])

function isWrappedComponent(value: unknown): value is ComponentType<TabIconProps> {
  return (
    typeof value === 'object' &&
    value !== null &&
    '$$typeof' in value &&
    typeof value.$$typeof === 'symbol' &&
    wrappedComponents.has(value.$$typeof)
  )
}

// tabBarIcon as react navigation calls it: a function of the tab's state that returns an
// element or an image descriptor. a memo or forwardRef component renders as an element.
export function tabIconValue(value: unknown, props: TabIconProps): unknown {
  if (typeof value === 'function') return value(props)
  return isWrappedComponent(value) ? createElement(value, props) : value
}

// the image descriptor a tabIconValue names, if it is one
export function resolveTabIcon(icon: unknown): ResolvedTabIcon | undefined {
  if (!icon || typeof icon !== 'object' || !('type' in icon)) return
  if (icon.type === 'image' && 'source' in icon) {
    const candidate: unknown = Array.isArray(icon.source) ? icon.source[0] : icon.source
    const source =
      typeof candidate === 'number' || typeof candidate === 'string'
        ? candidate
        : candidate &&
            typeof candidate === 'object' &&
            'uri' in candidate &&
            typeof candidate.uri === 'string'
          ? {
              uri: candidate.uri,
              scale:
                'scale' in candidate && typeof candidate.scale === 'number'
                  ? candidate.scale
                  : undefined,
            }
          : undefined
    if (source !== undefined)
      return {
        type: 'image',
        source,
        imageMode: 'tinted' in icon && icon.tinted === false ? 'original' : 'template',
      }
  }
  if (
    (icon.type !== 'sfSymbol' && icon.type !== 'xcasset') ||
    !('name' in icon) ||
    typeof icon.name !== 'string'
  )
    return
  const mode = 'renderingMode' in icon ? icon.renderingMode : undefined
  return {
    type: icon.type,
    name: icon.name,
    mode:
      mode === 'multicolor'
        ? 'original'
        : mode === 'monochrome'
          ? 'monochrome'
          : 'default',
  }
}
