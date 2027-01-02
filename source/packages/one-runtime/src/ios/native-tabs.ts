import { nativeAccessibility } from '../native/accessibility'
import {
  registerContainerHost,
  registerContainerPart,
  runWithDiscreteEventPriority,
  type ContainerHostChild,
} from '../web/react-client'
import {
  barImageSource,
  defaultBarAppearance,
  type BarAppearance,
} from './bar-appearance'
import { ContainerKind, ContainerRecord, type BarImage } from './container-record'
import { TABS, type RecordValue } from './container-schema'
import type { BarImageSource } from '../../../one-v3/src/router/uikitStackTypes'
import type { ContainerEvent } from './native-container'
import type { ColorValue, Host, Screen, TabIcon } from './nativeTabsContract'

// the native half of react-native-screens' ios tabs (RNSTabsHostIOS, RNSTabsScreenIOS) on a
// UITabBarController; upstream's javascript renders unchanged. they are host types: the host
// config writes the tabs record from the host's props and its screens' in the commit, and the
// controller (PeachTabs.mm, PeachDirectTabs) owns which screen is selected.

export const RNSTabsHostIOS = 'RNSTabsHostIOS'
export const RNSTabsScreenIOS = 'RNSTabsScreenIOS'
export const OneTabIcon = 'OneTabIcon'
export const OneTabBar = 'OneTabBar'

// keyed by the props types, so a name they gain or lose without a host here fails to compile
const hostProps = new Set(
  Object.keys({
    style: true,
    children: true,
    navStateRequest: true,
    rejectStaleNavStateUpdates: true,
    onTabSelected: true,
    onTabSelectionRejected: true,
    onTabSelectionPrevented: true,
    onMoreTabSelected: true,
    onTabAccessoryEnvironment: true,
    onTabBarHeight: true,
    tabBarHidden: true,
    nativeContainerBackgroundColor: true,
    colorScheme: true,
    layoutDirection: true,
    tabBarHiddenAnimationEnabled: true,
    tabBarTintColor: true,
    tabBarMinimizeBehavior: true,
    tabBarControllerMode: true,
    tabBarSidebarPreferredPlacement: true,
    bottomAccessoryHidden: true,
    prominentScreenKey: true,
    transitioningDelegate: true,
    customizationIdentifier: true,
    compactTabIdentifiers: true,
    nativeDefaults: true,
  } satisfies Record<keyof Host, true>),
)

const screenProps = new Set(
  Object.keys({
    style: true,
    pointerEvents: true,
    children: true,
    collapsable: true,
    onWillAppear: true,
    onDidAppear: true,
    onWillDisappear: true,
    onDidDisappear: true,
    screenKey: true,
    preventNativeSelection: true,
    title: true,
    badgeValue: true,
    orientation: true,
    tabBarItemTestID: true,
    tabBarItemAccessibilityLabel: true,
    specialEffects: true,
    isTitleUndefined: true,
    systemItem: true,
    tabRole: true,
    group: true,
    placement: true,
    allowsHiding: true,
    automaticallyActivatesSearch: true,
    tabBarHidden: true,
    tabBarHiddenAnimationEnabled: true,
    tabBarHiddenTransition: true,
    hasBottomAccessory: true,
    standardAppearance: true,
    scrollEdgeAppearance: true,
    iconType: true,
    iconSymbolRenderingMode: true,
    iconResourceName: true,
    iconImageSource: true,
    iconImageRenderingMode: true,
    selectedIconType: true,
    selectedIconSymbolRenderingMode: true,
    selectedIconResourceName: true,
    selectedIconImageSource: true,
    selectedIconImageRenderingMode: true,
    overrideScrollViewContentInsetAdjustmentBehavior: true,
    userInterfaceStyle: true,
  } satisfies Record<keyof Screen | 'children', true>),
)

// a host type's props carry the element's ref
function supported(props: object, names: Set<string>, component: string) {
  for (const key of Object.keys(props))
    if (key !== 'ref' && !names.has(key) && Reflect.get(props, key) !== undefined)
      throw new Error(`${component} prop ${key} has no core host`)
}

function color(
  value: ColorValue | undefined,
  processColor: BarAppearance['processColor'],
) {
  if (value == null) return undefined
  const processed: unknown = processColor(value)
  if (processed == null) throw new Error(`unrecognized native color ${String(value)}`)
  return processed
}

function tabsSpec(
  host: Host,
  screens: readonly { node: number; screen: Screen }[],
  icons: readonly { node: number; icon: TabIcon }[],
  accessory: number | undefined,
  bar: number | undefined,
  { processColor, resolveImage }: BarAppearance,
): RecordValue<typeof TABS> {
  const iconNode = (key: string, selected: boolean) =>
    icons.find(({ icon }) => icon.screenKey === key && icon.selected === selected)?.node
  const nativeDefaults = host.nativeDefaults === true
  return {
    requestKey: host.navStateRequest.selectedScreenKey,
    requestBase: host.navStateRequest.baseProvenance,
    rejectStale: host.rejectStaleNavStateUpdates,
    tabBarHidden: host.tabBarHidden,
    tabBarHiddenAnimationEnabled: host.tabBarHiddenAnimationEnabled,
    tint: color(host.tabBarTintColor, processColor),
    background: color(host.nativeContainerBackgroundColor, processColor),
    colorScheme: host.colorScheme,
    layoutDirection: host.layoutDirection,
    minimize: host.tabBarMinimizeBehavior,
    mode: host.tabBarControllerMode,
    sidebarPlacement: host.tabBarSidebarPreferredPlacement,
    accessory,
    bar,
    transitioningDelegate: host.transitioningDelegate,
    customizationIdentifier: host.customizationIdentifier,
    compactTabIdentifiers: host.compactTabIdentifiers,
    prominentScreenKey: host.prominentScreenKey,
    nativeDefaults,
    screens: screens.map(({ node, screen }) => {
      const reselect = screen.specialEffects?.repeatedTabSelection
      return {
        node,
        key: screen.screenKey,
        title: screen.isTitleUndefined === false ? screen.title : null,
        badge: screen.badgeValue,
        prevent: screen.preventNativeSelection,
        testID: screen.tabBarItemTestID,
        label: screen.tabBarItemAccessibilityLabel,
        popToRoot: reselect?.popToRoot,
        scrollToTop: reselect?.scrollToTop,
        customReselect: !nativeDefaults || reselect !== undefined,
        systemItem: screen.systemItem ?? 'none',
        search: screen.tabRole === 'search',
        group: screen.group,
        placement: screen.placement,
        allowsHiding: screen.allowsHiding,
        searchAutoFocus: screen.automaticallyActivatesSearch,
        tabBarHidden: screen.tabBarHidden,
        tabBarHiddenAnimationEnabled: screen.tabBarHiddenAnimationEnabled,
        hiddenTransition: screen.tabBarHiddenTransition,
        hasBottomAccessory: screen.hasBottomAccessory,
        icon: tabIcon(
          screen.iconType,
          screen.iconResourceName,
          screen.iconSymbolRenderingMode,
          screen.iconImageSource,
          screen.iconImageRenderingMode,
          resolveImage,
        ),
        selectedIcon: tabIcon(
          screen.selectedIconType ?? screen.iconType,
          screen.selectedIconResourceName,
          screen.selectedIconSymbolRenderingMode,
          screen.selectedIconImageSource,
          screen.selectedIconImageRenderingMode,
          resolveImage,
        ),
        iconNode: iconNode(screen.screenKey, false),
        selectedIconNode: iconNode(screen.screenKey, true),
        standardAppearance: screen.standardAppearance,
        scrollEdgeAppearance: screen.scrollEdgeAppearance,
        style: screen.userInterfaceStyle,
      }
    }),
  }
}

function tabIcon(
  type: Screen['iconType'],
  name: Screen['iconResourceName'],
  symbolMode: Screen['iconSymbolRenderingMode'],
  source: BarImageSource | undefined,
  imageMode: Screen['iconImageRenderingMode'],
  resolveImage: Parameters<typeof barImageSource>[1],
): BarImage | undefined {
  if (type === 'image') return barImageSource(source, resolveImage, imageMode)
  if (!name) return
  if (type === 'xcasset') return { type: 'xcasset', name, renderingMode: imageMode }
  return { type: 'symbol', name, renderingMode: symbolMode }
}

function isHost(props: object): props is Host {
  return (
    'navStateRequest' in props &&
    typeof props.navStateRequest === 'object' &&
    props.navStateRequest !== null &&
    'selectedScreenKey' in props.navStateRequest &&
    typeof props.navStateRequest.selectedScreenKey === 'string'
  )
}

function isScreen(props: object): props is Screen {
  return 'screenKey' in props && typeof props.screenKey === 'string'
}

function hostOf(props: object) {
  if (!isHost(props)) throw new Error('RNSTabsHostIOS requires a navStateRequest')
  return props
}

function isTabIcon(props: object): props is TabIcon {
  return (
    'screenKey' in props &&
    typeof props.screenKey === 'string' &&
    'selected' in props &&
    typeof props.selected === 'boolean' &&
    'size' in props &&
    typeof props.size === 'number'
  )
}

function tabIcons(children: readonly ContainerHostChild[]) {
  const found: { node: number; icon: TabIcon }[] = []
  for (const { node, type, props } of children)
    if (type === OneTabIcon && isTabIcon(props)) found.push({ node, icon: props })
  return found
}

function screens(children: readonly ContainerHostChild[]) {
  const found: { node: number; screen: Screen }[] = []
  for (const { node, type, props } of children)
    if (type === RNSTabsScreenIOS && isScreen(props)) found.push({ node, screen: props })
  return found
}

const GROUP = nativeAccessibility({ shouldGroupAccessibilityChildren: true })
const SCREEN_FILL = {
  position: 'absolute',
  top: 0,
  right: 0,
  bottom: 0,
  left: 0,
} as const

function tabsHost(appearance: BarAppearance) {
  return {
    kind: 'tabs',
    box(props: object) {
      supported(props, hostProps, RNSTabsHostIOS)
      return { rnStyle: hostOf(props).style, accessibility: GROUP }
    },
    record(props: object, children: readonly ContainerHostChild[]) {
      const host = hostOf(props)
      const accessory = host.bottomAccessoryHidden
        ? undefined
        : children.find(
            ({ type }) =>
              type !== RNSTabsScreenIOS && type !== OneTabIcon && type !== OneTabBar,
          )?.node
      const bar = children.find(({ type }) => type === OneTabBar)?.node
      return new ContainerRecord(ContainerKind.tabs)
        .write(
          TABS,
          tabsSpec(
            host,
            screens(children),
            tabIcons(children),
            accessory,
            bar,
            appearance,
          ),
        )
        .bytes()
    },
    event(
      props: object,
      children: readonly ContainerHostChild[],
      { event, payload }: ContainerEvent,
    ) {
      const host = hostOf(props)
      const nativeEvent = { nativeEvent: payload }
      if (event === 'tabAccessoryEnvironment')
        host.onTabAccessoryEnvironment?.(nativeEvent)
      else if (event === 'tabBarHeight')
        runWithDiscreteEventPriority(() => host.onTabBarHeight?.(nativeEvent), false)
      else if (event === 'tabSelected' || event === 'tabSelectionRejected') {
        if (typeof payload.selectedScreenKey !== 'string')
          throw new Error('native tabs require a selected screen key')
        if (event === 'tabSelectionRejected') host.onTabSelectionRejected?.(nativeEvent)
        else if (payload.actionOrigin === 'user')
          runWithDiscreteEventPriority(() => host.onTabSelected?.(nativeEvent), false)
        else host.onTabSelected?.(nativeEvent)
      } else if (event === 'tabSelectionPrevented')
        host.onTabSelectionPrevented?.(nativeEvent)
      else
        for (const { type, props: screen } of children)
          if (
            type === RNSTabsScreenIOS &&
            isScreen(screen) &&
            screen.screenKey === payload.screenKey
          ) {
            if (event === 'willAppear') screen.onWillAppear?.({ nativeEvent: {} })
            else if (event === 'didAppear') screen.onDidAppear?.({ nativeEvent: {} })
            else if (event === 'willDisappear')
              screen.onWillDisappear?.({ nativeEvent: {} })
            else if (event === 'didDisappear')
              screen.onDidDisappear?.({ nativeEvent: {} })
          }
    },
  }
}

// a react native app's tabs resolve colors and asset images through react native
export function registerTabsHost(type: string, appearance: BarAppearance) {
  registerContainerHost(type, tabsHost(appearance))
}

registerTabsHost(RNSTabsHostIOS, defaultBarAppearance)
registerContainerPart(OneTabIcon, {
  box(props) {
    if (!isTabIcon(props))
      throw new Error('OneTabIcon requires a screenKey, selected and size')
    return { rnStyle: { position: 'absolute', width: props.size, height: props.size } }
  },
})

// a layout's own tab bar, which the tabs place where the system bar would be
registerContainerPart(OneTabBar, {
  box() {
    return { rnStyle: { position: 'absolute', left: 0, right: 0, bottom: 0 } }
  },
})

registerContainerPart(RNSTabsScreenIOS, {
  box(props) {
    supported(props, screenProps, RNSTabsScreenIOS)
    if (!isScreen(props)) throw new Error('RNSTabsScreenIOS requires a screenKey')
    return {
      rnStyle: [
        props.style,
        { ...SCREEN_FILL, pointerEvents: props.pointerEvents ?? 'auto' },
      ],
    }
  },
})
