import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { NativeSafeAreaProviderHost } from '@one/runtime/ios/native-safe-area'
import { RNSSplitHost, RNSSplitScreen } from '@one/runtime/ios/native-split-view'
import {
  OneTabBar,
  OneTabIcon,
  RNSTabsHostIOS,
  RNSTabsScreenIOS,
} from '@one/runtime/ios/native-tabs'
import {
  HeaderHeightContext,
  HeaderShownContext,
} from '@one/runtime/ios/stack-header-contexts'
import { UIKitRouteActivity } from '@one/runtime/ios/uikit-route-activity'
import {
  UIKitRouteHost,
  UIKitStack,
  type StackAppearance,
  type StackChrome,
} from '@one/runtime/ios/uikit-stack'
import { NativeView } from '@one/runtime/native/view'
import { hasPendingViewTransitionUpdate } from '@one/runtime/web/dom-view-transition'
import {
  flushSyncWork,
  runWithDiscreteEventPriority,
} from '@one/runtime/web/react-client'
import {
  cloneElement,
  createContext,
  isValidElement,
  memo,
  startTransition,
  useCallback,
  useContext,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type ComponentProps,
} from 'react'
import { useSizeClass } from '../platform/adaptive/metrics.native'
import { assertSwiftUIValue } from '../platform/generated/swiftui'
import {
  borrowScreenHandles,
  useNativeHandle,
  useNativeHandles,
  type IOSScreenHandles,
  type NativeHandleCallback,
} from '../platform/nativeHandle.ios'
import { swiftSystemVersion } from '../platform/swiftSystemVersion.ios'
import { useSkin } from '../skin/context'
import {
  Root as RouterRoot,
  useAppRuntime,
  useRouteScope,
  type RootProps,
} from './routeContext'
import { SafeAreaInsetsContext } from './safeArea'
import {
  LayoutSplit,
  SplitHostContext,
  type SplitHostProps,
  type SplitProps,
} from './Split'
import {
  NavigatorScreens,
  StackHostContext,
  type ScreenEntry,
  type ScreenOptions,
} from './Stack'
import { StackRouteHeader } from './stackHeader'
import { resolveTabIcon, tabIconValue } from './tabOptions'
import { TabsHostContext } from './tabsHostContext'
import {
  NestedTabStackContext,
  TabStackAdoptionEnabledContext,
  type NestedTabStack,
} from './tabStackAdoption'
import { UIKitStackToolbarHost } from './uikitStackToolbar'
import type { ColorValue } from '../style/nativeStyleTypes'
import type {} from '@one/runtime/native/hostCallContract'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type { ContextType } from 'react'

const ColorSchemeContext = createContext<'light' | 'dark'>('light')

const chrome: StackChrome = {
  height: HeaderHeightContext,
  shown: HeaderShownContext,
  insets: SafeAreaInsetsContext,
  nativeDefaults: true,
  initialHeight({ landscape, modalPresentation, topInset, scale }) {
    const { interfaceIdiom, osVersion } = __peachCall('platformConstants')
    const island = topInset > 50
    const statusBar = Math.max(0, topInset - (island ? 5 + 1 / scale : 0))
    const largeDevice = interfaceIdiom === 'pad' || interfaceIdiom === 'tv'
    if (Number.parseInt(osVersion, 10) >= 26)
      return statusBar + (modalPresentation && !largeDevice ? 70 : island ? 60 : 64)
    if (largeDevice) return statusBar + (modalPresentation ? 56 : 50)
    return statusBar + (modalPresentation && !landscape ? 56 : 44)
  },
  resolveSheet(options, contentHeight) {
    const requested = options.sheetAllowedDetents
    const detents = requested === 'fitToContents' ? [-1] : requested
    const last = (detents?.length ?? 1) - 1
    const initial =
      options.sheetInitialDetentIndex === 'last' ? last : options.sheetInitialDetentIndex
    const undimmed =
      options.sheetLargestUndimmedDetentIndex === 'last'
        ? last
        : options.sheetLargestUndimmedDetentIndex === 'none'
          ? -1
          : options.sheetLargestUndimmedDetentIndex
    if (process.env.NODE_ENV === 'development') {
      if (detents?.some((value, index) => index > 0 && value < detents[index - 1]))
        throw new Error('Sheet detents must be in ascending order')
      if (
        initial !== undefined &&
        (!Number.isInteger(initial) || initial < 0 || initial > last)
      )
        throw new Error('The initial sheet detent is outside sheetAllowedDetents')
      if (
        undimmed !== undefined &&
        (!Number.isInteger(undimmed) || undimmed < -1 || undimmed > last)
      )
        throw new Error('The undimmed sheet detent is outside sheetAllowedDetents')
    }
    return {
      detents,
      contentHeight,
      initial,
      undimmed,
      grabberVisible: options.sheetGrabberVisible,
      cornerRadius: options.sheetCornerRadius,
      expandsWhenScrolledToEdge: options.sheetExpandsWhenScrolledToEdge,
    }
  },
}

const fonts = { regular: { fontWeight: '400' }, bold: { fontWeight: '600' } }
const light = {
  primary: '#007aff',
  background: '#f2f2f7',
  card: '#fff',
  text: '#000',
  notification: '#ff3b30',
}
const dark = {
  primary: '#0a84ff',
  background: '#000',
  card: '#1c1c1e',
  text: '#fff',
  notification: '#ff453a',
}
function foreground(value: number | undefined) {
  if (value === undefined) return '#fff'
  const red = value >>> 24
  const green = (value >>> 16) & 255
  const blue = (value >>> 8) & 255
  if (0.299 * red + 0.587 * green + 0.114 * blue <= 128) return '#fff'
  const channel = (input: number) => Math.round(input * 0.29)
  return `rgba(${channel(red)}, ${channel(green)}, ${channel(blue)}, ${(value & 255) / 255})`
}

function ScreenNativeHandle({
  callback,
}: {
  callback: NativeHandleCallback<IOSScreenHandles>
}) {
  const host = useContext(UIKitRouteHost)
  if (!host) throw new Error('a screen handle renders inside its uikit route')
  useNativeHandles(host, callback, borrowScreenHandles)
  return null
}

function UIKitStackHost({
  screens,
  stagedCard,
  dismissTo,
  onNativeHandle,
}: ComponentProps<NonNullable<ContextType<typeof StackHostContext>>>) {
  const host = useRef<PeachInstance>(null)
  useNativeHandle(host, onNativeHandle)
  const colors = useContext(ColorSchemeContext) === 'dark' ? dark : light
  const { normalizeColor } = useContext(BarAppearanceContext)
  const { navigation } = useAppRuntime()
  const removalPolicy = useSyncExternalStore(
    navigation.subscribeNativeRemovalPolicy,
    navigation.getNativeRemovalPolicy,
    navigation.getNativeRemovalPolicy,
  )
  const root = screens[0]
  const tab = useContext(NestedTabStackContext)
  const { depth, chain } = root.element.props
  const tabHeader =
    tab?.rootOptions.headerShown === true &&
    depth === tab.tabDepth + 1 &&
    chain[tab.tabDepth]?.file === tab.tabLayoutFile
      ? tab
      : undefined
  const [tabRoot, setTabRoot] = useState(() =>
    Number(root.key) < 0
      ? { key: root.key, href: root.href, provisional: root.key }
      : undefined,
  )
  const provisionalKey = tabRoot?.provisional
  if (tabRoot && root.key !== tabRoot.key) {
    setTabRoot(tabRoot.href === root.href ? { ...tabRoot, key: root.key } : undefined)
  }
  // the uikit search tab can activate its preloaded search controller before router focus.
  const routes = screens.map(({ name, key }, index) => ({
    name,
    key: index === 0 && tabRoot?.key === key ? tabRoot.provisional : key,
  }))
  const eventKey = (key: string) =>
    Number(key === provisionalKey ? (tabRoot?.key ?? key) : key)
  const skin = useSkin()
  const appearance: StackAppearance = {
    colors,
    fonts,
    foreground: (background) => foreground(normalizeColor(background)),
    largeTitleClassName: skin?.roles.get('page.title')?.className,
  }
  const stagedScreen = stagedCard?.active ? stagedCard.screen : undefined
  const top = screens[screens.length - 1]
  const [prepared, setPrepared] = useState(stagedScreen)
  const entering = prepared?.key === top.key ? prepared : undefined
  if (
    !entering &&
    (stagedScreen?.key !== prepared?.key || stagedScreen?.href !== prepared?.href)
  )
    setPrepared(stagedScreen)
  const displayed = entering ? [...screens.slice(0, -1), entering] : screens
  const displayedRoot = displayed[0]
  const rootScreen =
    tabHeader && displayedRoot.options.headerShown === false
      ? withTabRootHeader(displayedRoot, tabHeader)
      : displayedRoot
  const descriptors = Object.fromEntries(
    (stagedCard ? [...displayed, stagedCard.screen] : displayed).map((entry, index) => {
      const screen = index === 0 ? rootScreen : entry
      const { header, ...options } = screen.options
      const { onNativeHandle: onScreenHandle } = screen
      const dormant = index === screens.length && stagedCard?.active === false
      return [
        routes[index]?.key ?? screen.key,
        {
          route: screen,
          options,
          guardsRemoval: removalPolicy.has(Number(screen.key)),
          hasNestedLayout:
            screen.element.props.depth < screen.element.props.chain.length - 1,
          canGoBack: () => index > 0,
          render: () => (dormant ? null : screen.element),
          renderNativeHandle:
            !dormant && onScreenHandle
              ? () => <ScreenNativeHandle callback={onScreenHandle} />
              : undefined,
          renderHeader:
            !dormant && header
              ? () => (
                  <StackRouteHeader
                    render={header}
                    screen={screen}
                    previous={index === 1 ? rootScreen : screens[index - 1]}
                  />
                )
              : undefined,
          wrapHeader: (children: React.ReactNode) =>
            cloneElement(screen.element, { children }),
        },
      ]
    }),
  )
  return (
    <UIKitStack
      host={host}
      state={{ routes, index: routes.length - 1 }}
      descriptors={descriptors}
      appearance={appearance}
      chrome={chrome}
      dismiss={(count, completedNatively) =>
        startTransition(() =>
          dismissTo(screens[screens.length - 1 - count].key, completedNatively),
        )
      }
      onTransition={(type, key, closing) => {
        if (type === 'transitionEnd' && !closing && key === entering?.key)
          startTransition(() => setPrepared(undefined))
        navigation.emitRouteEvent(eventKey(key), { type, data: { closing } })
      }}
      onGestureCancel={(key) =>
        navigation.emitRouteEvent(eventKey(key), {
          type: 'gestureCancel',
          data: undefined,
        })
      }
      onDetentChange={(key, index) =>
        navigation.emitRouteEvent(eventKey(key), {
          type: 'sheetDetentChange',
          data: { index, stable: true },
        })
      }
    />
  )
}

const tabHeaderOptionKeys = [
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
]

const autoTabStackOptionKeys = new Set([
  ...tabHeaderOptionKeys,
  'contentStyle',
  'inactive',
  'statusBarStyle',
  'statusBarHidden',
  'statusBarAnimation',
  'autoHideHomeIndicator',
  'orientation',
  'keyboardHandlingEnabled',
])

const emptyAdoptedScreens: readonly ScreenEntry[] = []

function withTabRootHeader(screen: ScreenEntry, tab: NestedTabStack): ScreenEntry {
  const options = { ...screen.options }
  for (const key of tabHeaderOptionKeys) {
    const value = tab.rootOptions[key]
    if (value === undefined) delete options[key]
    else options[key] = value
  }
  options.title ??= tab.tabName
  return { ...screen, options }
}

function autoTabRootOptions(
  tabOptions: ScreenOptions,
  override?: Record<string, unknown>,
): ScreenOptions {
  const resolved: ScreenOptions = {}
  for (const [key, value] of Object.entries(tabOptions)) {
    if (value !== undefined && autoTabStackOptionKeys.has(key)) resolved[key] = value
  }
  if (override) {
    for (const [key, value] of Object.entries(override)) {
      if (value !== undefined && autoTabStackOptionKeys.has(key)) resolved[key] = value
    }
  }
  if (resolved.headerShown === undefined) resolved.headerShown = false
  return resolved
}

function AutoTabStack({
  screen,
  rootOptions,
  adoptedScreens,
  dismissAdopted,
  rootElement,
}: {
  screen: ScreenEntry
  rootOptions: ScreenOptions
  adoptedScreens: readonly ScreenEntry[]
  dismissAdopted: NestedTabStack['dismissAdopted']
  rootElement: ScreenEntry['element']
}) {
  const rootKey = rootElement.props.screenKey ?? rootElement.props.entry.key
  const rootFocused = screen.isFocused && adoptedScreens.length === 0
  const sceneStyle = screen.options.sceneStyle
  const rootScreen: ScreenEntry = {
    ...screen,
    key: String(rootKey),
    isFocused: rootFocused,
    options:
      sceneStyle && rootOptions.contentStyle === undefined
        ? { ...rootOptions, contentStyle: sceneStyle }
        : rootOptions,
    element: cloneElement(rootElement, { focused: rootFocused }),
  }
  const screens = [rootScreen, ...adoptedScreens]
  return (
    <UIKitStackHost
      screens={screens}
      focused={screens.at(-1)!}
      dismissTo={dismissAdopted}
    />
  )
}

function TabStack({
  screen,
  adoptedScreens,
  tabsLayoutFile,
  dismissAdopted,
}: {
  screen: ScreenEntry
  adoptedScreens: readonly ScreenEntry[]
  tabsLayoutFile?: string
  dismissAdopted?: (
    tabName: string,
    targetScreenKey: string,
    completedNatively: boolean,
  ) => void
}) {
  const { navigation } = useAppRuntime()
  const { depth, chain, screenKey, entry } = screen.element.props
  const rootKey = screenKey ?? entry.key
  const getOverride = useCallback(
    () => navigation.getScreenOptions(tabsLayoutFile).get(rootKey),
    [navigation, rootKey, tabsLayoutFile],
  )
  const override = useSyncExternalStore(
    navigation.subscribeOptions,
    getOverride,
    getOverride,
  )
  const tabLayoutFile = chain[depth]?.file ?? ''
  const value = useMemo(() => {
    const rootOptions = autoTabRootOptions(screen.options, override)
    const dismiss: NestedTabStack['dismissAdopted'] = (targetKey, completedNatively) =>
      dismissAdopted?.(screen.name, targetKey, completedNatively)
    return {
      tabName: screen.name,
      tabDepth: depth,
      tabLayoutFile,
      rootOptions,
      adoptedScreens,
      dismissAdopted: dismiss,
      wrapSlot: (outlet: ScreenEntry['element']) => (
        <AutoTabStack
          screen={screen}
          rootOptions={rootOptions}
          adoptedScreens={adoptedScreens}
          dismissAdopted={dismiss}
          rootElement={outlet}
        />
      ),
    } satisfies NestedTabStack
  }, [screen, depth, tabLayoutFile, override, adoptedScreens, dismissAdopted])
  if (depth >= chain.length - 1) return value.wrapSlot(screen.element)
  return (
    <NestedTabStackContext value={value}>
      {screen.options.sceneStyle ? (
        <NativeView style={[{ flex: 1 }, screen.options.sceneStyle]}>
          {screen.element}
        </NativeView>
      ) : (
        screen.element
      )}
    </NestedTabStackContext>
  )
}

const TAB_SWITCH_PAUSE_DELAY_MS = 320

const UIKitTabItem = memo(function UIKitTabItem({
  screen,
  idleColor,
  activeColor,
  idleTint,
  tint,
  labelStyle,
  processColor,
  isVisited,
  isActive,
  adoptedScreens,
  tabsLayoutFile,
  dismissAdopted,
}: {
  screen: ScreenEntry
  idleColor: ColorValue
  activeColor: ColorValue
  idleTint: ColorValue | undefined
  tint: ColorValue | undefined
  labelStyle: ScreenOptions['tabBarLabelStyle']
  processColor: ContextType<typeof BarAppearanceContext>['processColor']
  isVisited: boolean
  isActive: boolean
  adoptedScreens: readonly ScreenEntry[]
  tabsLayoutFile: string | undefined
  dismissAdopted: ComponentProps<
    NonNullable<ContextType<typeof TabsHostContext>>
  >['dismissAdopted']
}) {
  const { options } = screen
  if (options.tabBarRole !== undefined)
    assertSwiftUIValue(
      'Tabs.Screen.options.tabBarRole',
      'TabRole',
      options.tabBarRole,
      swiftSystemVersion(),
    )
  const { iconNodes, icon, selectedIcon } = useMemo(() => {
    const idle = tabIconValue(options.tabBarIcon, {
      focused: false,
      color: idleColor,
      size: 25,
    })
    const active = tabIconValue(options.tabBarIcon, {
      focused: true,
      color: activeColor,
      size: 25,
    })
    return {
      iconNodes: (
        <>
          {isValidElement(idle) ? (
            <OneTabIcon screenKey={screen.key} selected={false} size={25}>
              {idle}
            </OneTabIcon>
          ) : null}
          {isValidElement(active) ? (
            <OneTabIcon screenKey={screen.key} selected size={25}>
              {active}
            </OneTabIcon>
          ) : null}
        </>
      ),
      icon: resolveTabIcon(idle),
      selectedIcon: resolveTabIcon(active),
    }
  }, [screen.key, options.tabBarIcon, idleColor, activeColor])
  const repeat = options.tabBarRepeatedPressBehavior
  const repeatedTabSelection =
    repeat && typeof repeat === 'object'
      ? {
          popToRoot: !('popToTop' in repeat) || repeat.popToTop !== false,
          scrollToTop: !('scrollToTop' in repeat) || repeat.scrollToTop !== false,
        }
      : undefined
  const label =
    typeof options.tabBarLabel === 'string'
      ? options.tabBarLabel
      : options.tabBarRole === 'search' ||
          (options.tabBarSystemItem && options.tabBarSystemItem !== 'none')
        ? undefined
        : (options.title ?? screen.name)
  const itemAppearance = {
    tabBarItemTitleFontFamily: labelStyle?.fontFamily,
    tabBarItemTitleFontSize: labelStyle?.fontSize,
    tabBarItemTitleFontWeight:
      labelStyle?.fontWeight == null ? undefined : String(labelStyle.fontWeight),
    tabBarItemTitleFontStyle: labelStyle?.fontStyle,
    tabBarItemBadgeBackgroundColor: processColor(
      options.tabBarBadgeStyle?.backgroundColor,
    ),
    tabBarItemBadgeTextColor: processColor(options.tabBarBadgeStyle?.color),
  }
  const offsets = options.tabBarLabelPositionAdjustment
  const layout = (offset: NonNullable<typeof offsets>['stacked']) => ({
    normal: {
      ...itemAppearance,
      tabBarItemTitlePositionAdjustment: offset,
      tabBarItemTitleFontColor: processColor(idleTint ?? labelStyle?.color),
      tabBarItemIconColor: processColor(idleTint),
    },
    selected: {
      ...itemAppearance,
      tabBarItemTitlePositionAdjustment: offset,
      tabBarItemTitleFontColor: processColor(tint ?? labelStyle?.color),
      tabBarItemIconColor: processColor(tint),
    },
  })
  const barAppearance = {
    tabBarBackgroundColor: processColor(options.tabBarStyle?.backgroundColor),
    tabBarShadowColor: processColor(options.tabBarStyle?.shadowColor),
    tabBarBlurEffect: options.tabBarBlurEffect,
    stacked: layout(offsets?.stacked),
    inline: layout(offsets?.inline),
    compactInline: layout(offsets?.compactInline),
  }
  const hasAppearance =
    tint !== undefined ||
    idleTint !== undefined ||
    labelStyle !== undefined ||
    options.tabBarBadgeStyle !== undefined ||
    offsets !== undefined ||
    barAppearance.tabBarBackgroundColor != null ||
    barAppearance.tabBarShadowColor != null ||
    options.tabBarBlurEffect !== undefined
  const edge = options.tabBarScrollEdgeAppearance
  const scrollEdgeAppearance =
    edge === null
      ? undefined
      : edge === undefined
        ? hasAppearance
          ? barAppearance
          : undefined
        : {
            ...barAppearance,
            tabBarBackgroundColor: processColor(edge.backgroundColor),
            tabBarShadowColor: processColor(edge.shadowColor),
            tabBarBlurEffect: edge.blurEffect,
          }
  return (
    <>
      {iconNodes}
      <RNSTabsScreenIOS
        screenKey={screen.key}
        title={label}
        isTitleUndefined={label === undefined}
        systemItem={options.tabBarSystemItem}
        tabRole={options.tabBarRole === 'search' ? 'search' : undefined}
        group={options.tabGroup}
        placement={options.tabBarItemPlacement}
        allowsHiding={options.tabBarItemAllowsHiding}
        automaticallyActivatesSearch={options.tabBarSearchAutoFocus}
        tabBarHidden={
          options.tabBarHidden ??
          (options.tabBarStyle?.display === undefined
            ? undefined
            : options.tabBarStyle.display === 'none')
        }
        tabBarHiddenAnimationEnabled={
          options.tabBarHiddenAnimationEnabled ?? options.tabBarVisibilityAnimationEnabled
        }
        tabBarHiddenTransition={options.tabBarHiddenTransition}
        hasBottomAccessory={options.tabBarBottomAccessory !== undefined}
        standardAppearance={hasAppearance ? barAppearance : undefined}
        scrollEdgeAppearance={scrollEdgeAppearance}
        iconType={icon?.type}
        iconImageSource={icon?.source}
        iconImageRenderingMode={icon?.imageMode}
        iconResourceName={icon?.name}
        iconSymbolRenderingMode={icon?.mode}
        selectedIconType={selectedIcon?.type}
        selectedIconImageSource={selectedIcon?.source}
        selectedIconImageRenderingMode={selectedIcon?.imageMode}
        selectedIconResourceName={selectedIcon?.name}
        selectedIconSymbolRenderingMode={selectedIcon?.mode}
        preventNativeSelection={options.tabBarSelectionEnabled === false}
        specialEffects={repeatedTabSelection ? { repeatedTabSelection } : undefined}
        badgeValue={
          typeof options.tabBarBadge === 'string' ||
          typeof options.tabBarBadge === 'number'
            ? String(options.tabBarBadge)
            : undefined
        }
        tabBarItemTestID={
          typeof options.tabBarButtonTestID === 'string'
            ? options.tabBarButtonTestID
            : undefined
        }
        tabBarItemAccessibilityLabel={
          typeof options.tabBarAccessibilityLabel === 'string'
            ? options.tabBarAccessibilityLabel
            : label === '' && typeof options.title === 'string'
              ? options.title
              : undefined
        }
      >
        {options.tabBarSelectionEnabled === false ? null : options.lazy !== true ||
          isVisited ||
          options.tabBarRole === 'search' ? (
          <UIKitRouteActivity inactive={options.inactive ?? 'pause'} active={isActive}>
            <TabStack
              screen={screen}
              adoptedScreens={adoptedScreens}
              tabsLayoutFile={tabsLayoutFile}
              dismissAdopted={dismissAdopted}
            />
          </UIKitRouteActivity>
        ) : null}
      </RNSTabsScreenIOS>
    </>
  )
})

function UIKitTabsHost({
  screens,
  focused,
  select,
  tabForLocation,
  onNativeHandle,
  compactTabNames,
  adoptedScreensByTab,
  dismissAdopted,
  tabsLayoutFile,
  onTabPress,
  tabBar,
}: ComponentProps<NonNullable<ContextType<typeof TabsHostContext>>>) {
  const host = useRef<PeachInstance>(null)
  useNativeHandle(host, onNativeHandle)
  const colors = useContext(ColorSchemeContext) === 'dark' ? dark : light
  const { processColor } = useContext(BarAppearanceContext)
  const { navigation } = useAppRuntime()
  const nativeSelection = useRef(focused.key)
  const pending = useRef<{ key: string; finish(accepted: boolean): void } | undefined>(
    undefined,
  )
  const [requestedTab, setRequestedTab] = useState<string>()
  const [visited, setVisited] = useState(() => new Set<string>())
  const [effectsTab, setEffectsTab] = useState(focused.key)
  const [accessoryEnvironment, setAccessoryEnvironment] = useState<'regular' | 'inline'>(
    'regular',
  )
  // pause the outgoing tab after the native tab bar transition settles so effect teardown
  // does not contend with the tab pill animation
  useEffect(() => {
    if (effectsTab === focused.key) return
    const timer = setTimeout(() => {
      startTransition(() => setEffectsTab(focused.key))
    }, TAB_SWITCH_PAUSE_DELAY_MS)
    return () => clearTimeout(timer)
  }, [effectsTab, focused.key])
  if (!visited.has(focused.key)) setVisited(new Set(visited).add(focused.key))
  const {
    tabBarMinimizeBehavior: minimizeBehavior,
    tabBarActiveTintColor: tint,
    tabBarInactiveTintColor: idleTint,
    tabBarLabelStyle: labelStyle,
    tabBarControllerMode,
    tabBarSidebarPreferredPlacement,
    tabBarBottomAccessory,
    transitioningDelegate,
    tabCustomizationIdentifier,
  } = focused.options
  const prominentScreenKey = screens.find(
    ({ options }) => options.href !== null && options.tabBarRole === 'prominent',
  )?.key
  useLayoutEffect(() => {
    if (!transitioningDelegate || !focused.isFocused) return
    return navigation.subscribeNativeTabSelection((from, to) => {
      const fromKey = tabForLocation(from)
      const key = tabForLocation(to)
      if (!fromKey || !key || fromKey === key || key === nativeSelection.current) return
      return new Promise<boolean>((finish) => {
        pending.current = { key, finish }
        setRequestedTab(key)
      })
    })
  }, [navigation, transitioningDelegate, focused.isFocused, tabForLocation])
  useLayoutEffect(() => {
    if (requestedTab === focused.key) setRequestedTab(undefined)
  }, [requestedTab, focused.key])
  useLayoutEffect(() => () => pending.current?.finish(false), [])
  const tabScreens = screens.filter(({ options }) => options.href !== null)
  const bottomAccessory =
    tabBarBottomAccessory ??
    tabScreens.find(({ options }) => options.tabBarBottomAccessory !== undefined)?.options
      .tabBarBottomAccessory
  return (
    <RNSTabsHostIOS
      ref={host}
      nativeDefaults
      compactTabIdentifiers={compactTabNames?.map((name) => {
        const screen = tabScreens.find((screen) => screen.name === name)
        if (!screen) throw new Error(`compactTabNames names no visible tab: ${name}`)
        return screen.key
      })}
      style={{ flex: 1 }}
      navStateRequest={{
        selectedScreenKey: requestedTab ?? focused.key,
        baseProvenance: 0,
      }}
      tabBarTintColor={tint}
      onTabAccessoryEnvironment={({ nativeEvent: { environment } }) => {
        if (environment === 'regular' || environment === 'inline')
          setAccessoryEnvironment(environment)
      }}
      transitioningDelegate={transitioningDelegate}
      customizationIdentifier={tabCustomizationIdentifier}
      prominentScreenKey={prominentScreenKey}
      tabBarControllerMode={
        tabBarControllerMode === 'auto' ? 'automatic' : tabBarControllerMode
      }
      tabBarSidebarPreferredPlacement={
        tabBarSidebarPreferredPlacement === 'auto'
          ? 'automatic'
          : tabBarSidebarPreferredPlacement
      }
      tabBarMinimizeBehavior={
        minimizeBehavior === 'onScrollDown' || minimizeBehavior === 'onScrollUp'
          ? minimizeBehavior
          : minimizeBehavior === 'none'
            ? 'never'
            : 'automatic'
      }
      onTabSelected={({ nativeEvent }) => {
        const { actionOrigin, selectedScreenKey, isRepeated } = nativeEvent
        if (typeof selectedScreenKey !== 'string') return
        nativeSelection.current = selectedScreenKey
        if (actionOrigin === 'programmatic-js') {
          const request = pending.current
          if (request?.key === selectedScreenKey) {
            pending.current = undefined
            request.finish(true)
          }
        } else if (isRepeated === true) {
          onTabPress?.(selectedScreenKey)
        } else if (selectedScreenKey !== focused.key) {
          onTabPress?.(selectedScreenKey)
          // uikit already shows a tab whose content is mounted, so its route catches up
          // in a transition; a lazy tab's first content renders before the frame
          const options = tabScreens.find(({ key }) => key === selectedScreenKey)?.options
          const mounted =
            options?.lazy !== true ||
            visited.has(selectedScreenKey) ||
            options.tabBarRole === 'search'
          select(selectedScreenKey, !mounted)
        }
      }}
      onTabSelectionPrevented={({ nativeEvent }) => {
        const { preventedScreenKey } = nativeEvent
        if (typeof preventedScreenKey === 'string') onTabPress?.(preventedScreenKey)
      }}
      onTabSelectionRejected={({ nativeEvent }) => {
        const request = pending.current
        if (!request || request.key !== nativeEvent.rejectedScreenKey) return
        pending.current = undefined
        const accepted = nativeEvent.selectedScreenKey === request.key
        if (!accepted) setRequestedTab(undefined)
        request.finish(accepted)
      }}
    >
      {tabScreens.map((screen) => (
        <UIKitTabItem
          key={screen.key}
          screen={screen}
          idleColor={idleTint ?? colors.text}
          activeColor={tint ?? colors.primary}
          idleTint={idleTint}
          tint={tint}
          labelStyle={labelStyle}
          processColor={processColor}
          isVisited={visited.has(screen.key)}
          isActive={
            screen === focused || screen.key === effectsTab || screen.key === requestedTab
          }
          adoptedScreens={adoptedScreensByTab?.get(screen.name) ?? emptyAdoptedScreens}
          tabsLayoutFile={tabsLayoutFile}
          dismissAdopted={dismissAdopted}
        />
      ))}
      {bottomAccessory && (
        <NativeSafeAreaProviderHost style={{ position: 'absolute', top: 0, left: 0 }}>
          {bottomAccessory(accessoryEnvironment)}
        </NativeSafeAreaProviderHost>
      )}
      {tabBar !== undefined && <OneTabBar>{tabBar}</OneTabBar>}
    </RNSTabsHostIOS>
  )
}

function UIKitSplitHost({
  collapsed,
  screens,
  sidebar,
  focusedSidebar,
  content,
  detail,
  dismissTo,
  sidebarWidth,
  columnVisibility,
  preferredCompactColumn,
  setColumnVisibility,
}: SplitHostProps) {
  const nested = useContext(NestedTabStackContext)
  const scope = useRouteScope()
  const { navigation } = useAppRuntime()
  const layout = scope?.chain[scope.depth]?.file
  useLayoutEffect(() => {
    if (!collapsed || !layout) return
    // UIKit needs the new card committed with the split's existing stack.
    return navigation.registerImmediateLayout(layout)
  }, [collapsed, layout, navigation])
  const ownsTab =
    scope &&
    nested &&
    scope.depth === nested.tabDepth &&
    scope.chain[scope.depth]?.file === nested.tabLayoutFile
  const adopted = ownsTab ? nested.adoptedScreens : emptyAdoptedScreens
  if (collapsed) {
    const compact = [...screens, ...adopted]
    return (
      <UIKitStackHost
        screens={compact}
        focused={compact.at(-1)!}
        dismissTo={(key, completedNatively) => {
          if (adopted.length) nested?.dismissAdopted(key, completedNatively)
          else dismissTo(key, completedNatively)
        }}
      />
    )
  }

  const compactColumn =
    preferredCompactColumn === 'sidebar'
      ? 'primary'
      : preferredCompactColumn === 'content' && content
        ? 'supplementary'
        : 'secondary'
  const mode =
    columnVisibility === 'detailOnly'
      ? 'secondaryOnly'
      : columnVisibility === 'doubleColumn' || !content
        ? 'oneBesideSecondary'
        : 'twoBesideSecondary'
  return (
    <RNSSplitHost
      key={content ? 'three-column' : 'two-column'}
      style={{ flex: 1 }}
      preferredSplitBehavior="tile"
      preferredDisplayMode={mode}
      primaryBackgroundStyle="sidebar"
      showSecondaryToggleButton
      topColumnForCollapsing={compactColumn}
      columnMetrics={{
        ...(sidebarWidth?.min !== undefined && {
          minimumPrimaryColumnWidth: sidebarWidth.min,
        }),
        ...(sidebarWidth?.ideal !== undefined && {
          preferredPrimaryColumnWidthOrFraction: sidebarWidth.ideal,
        }),
        ...(sidebarWidth?.max !== undefined && {
          maximumPrimaryColumnWidth: sidebarWidth.max,
        }),
      }}
      onDisplayModeWillChange={({ nativeEvent }) => {
        const next = nativeEvent.nextDisplayMode
        if (next === mode) return
        if (next === 'secondaryOnly') setColumnVisibility('detailOnly')
        else if (
          next === 'twoBesideSecondary' ||
          next === 'twoOverSecondary' ||
          next === 'twoDisplaceSecondary'
        )
          setColumnVisibility('all')
        else if (next === 'oneBesideSecondary' || next === 'oneOverSecondary')
          setColumnVisibility(content ? 'doubleColumn' : 'all')
      }}
    >
      <RNSSplitScreen>
        {focusedSidebar && (
          <NavigatorScreens screens={sidebar} focused={focusedSidebar} inactive="pause" />
        )}
      </RNSSplitScreen>
      {content && <RNSSplitScreen>{content.element}</RNSSplitScreen>}
      <RNSSplitScreen insetToHorizontalSafeArea>
        {detail.length > 0 && (
          <UIKitStackHost
            screens={detail}
            focused={detail.at(-1)!}
            dismissTo={dismissTo}
          />
        )}
      </RNSSplitScreen>
    </RNSSplitHost>
  )
}

function UIKitSplit(props: SplitProps) {
  const { horizontal } = useSizeClass()
  return (
    <LayoutSplit {...props} Host={UIKitSplitHost} collapsed={horizontal !== 'regular'} />
  )
}

function scheduleNavigation(update: () => void, immediate = false) {
  if (immediate || hasPendingViewTransitionUpdate()) {
    runWithDiscreteEventPriority(update, false)
    if (immediate) flushSyncWork()
  } else {
    startTransition(update)
  }
}

export function UIKitRoot({
  scheme,
  ...props
}: RootProps & { scheme: 'light' | 'dark' }) {
  return (
    <ColorSchemeContext value={scheme}>
      <TabStackAdoptionEnabledContext value={true}>
        <StackHostContext value={UIKitStackHost}>
          <TabsHostContext value={UIKitTabsHost}>
            <UIKitStackToolbarHost>
              <SplitHostContext value={UIKitSplit}>
                <RouterRoot {...props} scheduleNavigation={scheduleNavigation} />
              </SplitHostContext>
            </UIKitStackToolbarHost>
          </TabsHostContext>
        </StackHostContext>
      </TabStackAdoptionEnabledContext>
    </ColorSchemeContext>
  )
}
