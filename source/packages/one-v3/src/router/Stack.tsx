import {
  Children,
  createContext,
  Fragment,
  isValidElement,
  startTransition,
  useCallback,
  useContext,
  useEffectEvent,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type ComponentType,
  type ReactElement,
  type ReactNode,
} from 'react'
import { navigationView, useNavigation, type NavigationView } from './hooks'
import { InactiveBoundary, type InactiveMode } from './inactive'
import { routeParamsWithDefaults } from './navigation'
import {
  PresentationScreen,
  presentationType,
  type SheetPresentationOptions,
} from './Presentations'
import {
  RouteView,
  useAppRuntime,
  useIsFocused,
  useNavigationState,
  useRouteScope,
  type RouteViewProps,
} from './routeContext'
import { NavigatorScreensContext, type ScreenSet } from './routeRenderContext'
import {
  StackHeader,
  StackSearchBar,
  stackHeaderOptions,
  type StackHeaderProps,
} from './stackHeader'
import {
  fallbackScreen,
  layoutIndexScreenAliases,
  layoutScreenAtLocation,
  stackFrames,
  type StackFrame,
} from './stackState'
import { StackToolbar, stackToolbarOptions, type StackToolbarProps } from './stackToolbar'
import {
  NestedTabStackContext,
  ParentTabStackContext,
  TabStackAdoptionEnabledContext,
  partitionTabsStack,
  type ParentTabStack,
} from './tabStackAdoption'
import { ZoomLayers } from './zoomLayers'
import type { UINavigationController } from '../../native/apple/sdk/ios-types/UIKit'
import type { IOSScreenHandles, NativeHandleCallback } from '../platform/nativeHandle.ios'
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
import type { NavigationEvent, NavigationTarget } from './navigation'
import type { Href } from './routeTypes'
import type { TabBarIcon } from './tabOptions'
import type {
  HeaderItem,
  HeaderSearchOptions,
  UIKitStackOptions,
} from './uikitStackTypes'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

export type ScreenOptions = SheetPresentationOptions & {
  header?: (props: {
    back?: { title: string | undefined; href: string | undefined }
    options: ScreenOptions
    route: Pick<ScreenEntry, 'key' | 'name' | 'params'>
    navigation: NavigationView
  }) => ReactNode
  headerTitle?: UIKitStackOptions['headerTitle']
  headerSubtitle?: UIKitStackOptions['headerSubtitle']
  headerTintColor?: UIKitStackOptions['headerTintColor']
  headerBackVisible?: UIKitStackOptions['headerBackVisible']
  unstable_headerLeftItems?: UIKitStackOptions['unstable_headerLeftItems']
  unstable_headerRightItems?: UIKitStackOptions['unstable_headerRightItems']
  headerBackground?: UIKitStackOptions['headerBackground']
  headerBackIcon?: UIKitStackOptions['headerBackIcon']
  headerBackButtonDisplayMode?: UIKitStackOptions['headerBackButtonDisplayMode']
  hidesBottomBarWhenPushed?: UIKitStackOptions['hidesBottomBarWhenPushed']
  headerMinimizationBehavior?: UIKitStackOptions['headerMinimizationBehavior']
  headerRestorationBehavior?: UIKitStackOptions['headerRestorationBehavior']
  safeAreaAdjustment?: UIKitStackOptions['safeAreaAdjustment']
  keyboardHandlingEnabled?: boolean
  /** What the screen does while hidden: stays live, pauses, or unmounts. */
  inactive?: InactiveMode
  presentation?: string
  popover?: UIKitStackOptions['popover']
  adaptivePresentation?: UIKitStackOptions['adaptivePresentation']
  transitioningDelegate?: UIKitStackOptions['transitioningDelegate']
  preferredTransition?: UIKitStackOptions['preferredTransition']
  sheetSelectedDetentIndex?: UIKitStackOptions['sheetSelectedDetentIndex']
  sheetPrefersPageSizing?: UIKitStackOptions['sheetPrefersPageSizing']
  sheetSourceIdentifier?: UIKitStackOptions['sheetSourceIdentifier']
  sheetBackgroundEffect?: UIKitStackOptions['sheetBackgroundEffect']
  sheetWidthFollowsPreferredContentSizeWhenEdgeAttached?: UIKitStackOptions['sheetWidthFollowsPreferredContentSizeWhenEdgeAttached']
  headerSearchBarOptions?: HeaderSearchOptions
  tabBarActiveTintColor?: ColorValue
  tabBarInactiveTintColor?: ColorValue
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
  /** Tabs. Pushes this href when the tab is pressed; the tab never selects and needs no route file. */
  action?: Href
  tabBarSystemItem?: TabBarSystemItem
  tabBarVisibilityAnimationEnabled?: boolean
  sceneStyle?: StyleProp<ViewStyle>
  title?: string
  headerShown?: boolean
  headerTransparent?: boolean
  gestureEnabled?: boolean
  tabBarIcon?: TabBarIcon
  tabBarLabel?: string
  tabBarBadge?: string | number
  tabBarAccessibilityLabel?: string
  tabBarButtonTestID?: string
  [key: string]: unknown
}

type ScreenListeners = {
  [Type in NavigationEvent['type']]?: (
    event: Extract<NavigationEvent, { type: Type }>,
  ) => void
}

interface ScreenProps {
  name?: string
  children?: ReactNode
  initialParams?: RouteParams
  /** iOS Stack. Receives each rendered instance's borrowed controllers after mount and null once it retires. */
  onNativeHandle?: NativeHandleCallback<IOSScreenHandles>
  getId?: (props: { params?: RouteParams }) => string | undefined
  redirect?: boolean
  listeners?:
    | ScreenListeners
    | ((props: {
        route: Pick<ScreenEntry, 'key' | 'name' | 'params'>
        navigation: NavigationView
      }) => ScreenListeners)
  options?:
    | ScreenOptions
    | ((props: { route: { name: string; params: RouteParams } }) => ScreenOptions)
}

export interface ProtectedProps {
  guard: boolean
  redirectTo?: NavigationTarget
  children?: ReactNode
}

function optionsWithHeader(
  options: ScreenProps['options'],
  children: ReactNode,
): ScreenProps['options'] {
  const controls = Children.toArray(children).filter(
    (child) =>
      isValidElement(child) &&
      (child.type === StackHeader ||
        child.type === StackSearchBar ||
        child.type === StackToolbar),
  )
  if (!controls.length) return options
  const configure = (base: ScreenOptions) => {
    let resolved = base
    for (const child of controls) {
      if (isValidElement<StackHeaderProps>(child) && child.type === StackHeader)
        resolved = stackHeaderOptions(resolved, child.props)
      else if (
        isValidElement<HeaderSearchOptions>(child) &&
        child.type === StackSearchBar
      )
        resolved = { ...resolved, headerSearchBarOptions: child.props }
      else if (isValidElement<StackToolbarProps>(child) && child.type === StackToolbar)
        resolved = { ...resolved, ...stackToolbarOptions(child.props) }
    }
    return resolved
  }
  if (typeof options === 'function') return (props) => configure(options(props))
  return configure(options ?? {})
}

export function Screen({ options, children }: ScreenProps) {
  const navigation = useNavigation()
  const configured = useMemo(
    () => optionsWithHeader(options, children),
    [options, children],
  )
  useLayoutEffect(() => {
    if (configured && typeof configured !== 'function') navigation.setOptions(configured)
  }, [navigation, configured])
  return null
}

export function Protected({ guard, children }: ProtectedProps) {
  return guard ? children : null
}

export interface ScreenEntry {
  key: string
  name: string
  params: RouteParams
  href: Extract<Href, string>
  isFocused: boolean
  element: ReactElement<RouteViewProps>
  options: ScreenOptions
  listeners?: ScreenProps['listeners']
  onNativeHandle?: ScreenProps['onNativeHandle']
  // the Zoom.Source this screen was pushed from
  zoom?: string
}

function ScreenEventSubscription({ screen }: { screen: ScreenEntry }) {
  const { navigation } = useAppRuntime()
  const { chain, depth, entry, screenKey } = screen.element.props
  const key = screenKey ?? entry.key
  const level = Math.max(0, depth - 1)
  const { isFocused } = screen
  const binding = useMemo(
    () => navigationView(navigation, chain, level, level, key, isFocused),
    [navigation, chain, level, key, isFocused],
  )
  const listeners =
    typeof screen.listeners === 'function'
      ? screen.listeners({
          route: { key: String(key), name: screen.name, params: screen.params },
          navigation: binding,
        })
      : screen.listeners
  const report = useEffectEvent((event: NavigationEvent) => {
    const listener = listeners?.[event.type]
    if (listener) Reflect.apply(listener, undefined, [event])
  })
  const guardsRemoval = !!listeners?.beforeRemove
  const observesState = !!listeners?.state
  useLayoutEffect(
    () => navigation.subscribeRouteEvent(key, (event) => report(event)),
    [navigation, key],
  )
  useLayoutEffect(() => {
    if (guardsRemoval)
      return navigation.subscribeBeforeRemove(key, (event) => report(event))
  }, [navigation, key, guardsRemoval])
  useLayoutEffect(() => {
    if (observesState)
      return navigation.subscribe(() => report({ type: 'state', target: String(key) }))
  }, [navigation, key, observesState])
  useLayoutEffect(() => {
    if (!screen.isFocused) return
    const target = String(key)
    report({ type: 'focus', target })
    return () => report({ type: 'blur', target })
  }, [key, screen.isFocused])
  return null
}

export function NavigatorScreenListeners({ screens }: { screens: ScreenEntry[] }) {
  return screens.map((screen) =>
    screen.listeners ? (
      <ScreenEventSubscription key={screen.key} screen={screen} />
    ) : null,
  )
}

export const StackHostContext = /* @__PURE__ */ createContext<
  | ComponentType<
      ScreenSet & {
        dismissTo(key: string, completedNatively: boolean): void
        stagedCard?: { screen: ScreenEntry; active: boolean }
        onNativeHandle?: NativeHandleCallback<UINavigationController>
      }
    >
  | undefined
>(undefined)

function canonicalScreenDeclarations<T>(
  declarations: Map<string, T>,
  other: ReadonlyMap<string, unknown>,
  aliases: ReadonlyMap<string, string>,
) {
  const canonical = new Map<string, T>()
  for (const [name, declaration] of declarations) {
    const fileName = aliases.get(name)
    if (fileName !== undefined && (declarations.has(fileName) || other.has(fileName)))
      continue
    canonical.set(fileName ?? name, declaration)
  }
  return canonical
}

export function layoutChildren(
  children: ReactNode,
  aliases?: ReadonlyMap<string, string>,
) {
  const screens = new Map<
    string,
    Pick<
      ScreenProps,
      'options' | 'initialParams' | 'getId' | 'listeners' | 'onNativeHandle'
    >
  >()
  const denied = new Map<string, NavigationTarget | undefined>()
  const custom: ReactNode[] = []
  const controls: ReactNode[] = []
  function visit(nodes: ReactNode, protection?: ProtectedProps) {
    Children.forEach(nodes, (child) => {
      if (child === null || child === undefined) return
      if (isValidElement<ScreenProps>(child) && child.type === Screen) {
        if (!child.props.name) return
        if (protection?.guard === false)
          denied.set(child.props.name, protection.redirectTo)
        else if (child.props.redirect) denied.set(child.props.name, undefined)
        else
          screens.set(child.props.name, {
            options: optionsWithHeader(child.props.options, child.props.children),
            initialParams: child.props.initialParams,
            getId: child.props.getId,
            listeners: child.props.listeners,
            onNativeHandle: child.props.onNativeHandle,
          })
      } else if (
        isValidElement(child) &&
        (child.type === StackHeader ||
          child.type === StackSearchBar ||
          child.type === StackToolbar)
      ) {
        if (protection?.guard !== false) controls.push(child)
      } else if (isValidElement<ProtectedProps>(child) && child.type === Protected) {
        visit(
          child.props.children,
          protection?.guard === false ? protection : child.props,
        )
      } else if (
        isValidElement<{ children: ReactNode }>(child) &&
        child.type === Fragment
      ) {
        visit(child.props.children, protection)
      } else if (protection?.guard !== false) {
        custom.push(child)
      }
    })
  }
  visit(children)
  if (aliases?.size) {
    return {
      screens: canonicalScreenDeclarations(screens, denied, aliases),
      denied: canonicalScreenDeclarations(denied, screens, aliases),
      custom,
      controls,
    }
  }
  return { screens, denied, custom, controls }
}

export interface LayoutNavigatorProps {
  children?: ReactNode
  initialRouteName?: string
  screenOptions?: ScreenProps['options']
}

export function resolveScreenOptions(
  defaults: ScreenProps['options'],
  screen: ScreenProps['options'],
  name: string,
  params: RouteParams,
): ScreenOptions {
  const props = { route: { name, params } }
  return {
    ...(typeof defaults === 'function' ? defaults(props) : defaults),
    ...(typeof screen === 'function' ? screen(props) : screen),
  }
}

export function NavigatorScreens({
  screens,
  focused,
  inactive,
}: ScreenSet & { inactive: InactiveMode }) {
  return screens.map((screen) => (
    <InactiveBoundary
      key={screen.key}
      hidden={screen !== focused}
      inactive={screen.options.inactive ?? inactive}
    >
      {screen.element}
    </InactiveBoundary>
  ))
}

export function useLayoutNavigator({ children, initialRouteName }: LayoutNavigatorProps) {
  const scope = useRouteScope()
  const parentFocused = useIsFocused()
  const { navigation } = useAppRuntime()
  const state = useNavigationState()
  const layout = scope?.chain[scope.depth]
  const aliases = useMemo(
    () => (layout ? layoutIndexScreenAliases(state.routes, layout) : undefined),
    [state.routes, layout],
  )
  const config = useMemo(() => layoutChildren(children, aliases), [children, aliases])
  const entry = scope?.entry
  const screenKey = scope?.screenKey
  const frames = useMemo(
    () => (entry && layout ? stackFrames(state, layout, entry, screenKey) : []),
    [state, layout, entry, screenKey],
  )
  const current = frames.at(-1)
  const denied = current && config.denied.has(current.name)
  const redirect = current && denied && config.denied.get(current.name)
  const fallback =
    denied && layout && current
      ? fallbackScreen(
          state.routes,
          layout,
          config.denied,
          current.entry.location.match?.params ?? {},
          initialRouteName,
        )
      : undefined
  const paramDefaults = scope?.paramDefaults
  const layoutParams = entry?.location.match?.params
  useLayoutEffect(() => {
    if (
      !layout ||
      !layoutParams ||
      ![...config.screens.values()].some(({ getId }) => getId)
    )
      return
    return navigation.registerScreenIdentity((location) => {
      if (location.match?.route.layouts.at(-1)?.file !== layout.file) return
      const name = layoutScreenAtLocation(layout, location, layoutParams)
      if (name === undefined) return
      const screen = config.screens.get(name)
      const defaults =
        screen?.initialParams === undefined
          ? paramDefaults
          : routeParamsWithDefaults(screen.initialParams, paramDefaults)
      const id = screen?.getId?.({
        params: routeParamsWithDefaults(location.params, defaults),
      })
      if (id !== undefined) return JSON.stringify([layout.file, name, id])
    })
  }, [navigation, layout, layoutParams, config, paramDefaults])

  useLayoutEffect(() => {
    if (!denied || !parentFocused) return
    const target = redirect || fallback
    if (target) void navigation.replace(target).catch(console.error)
  }, [denied, parentFocused, redirect, fallback, navigation])

  return {
    config,
    frames,
    current,
    denied,
    parentFocused,
    layout,
    paramDefaults,
    state,
    entry,
    screenKey,
    scope,
  }
}

export function useStackLayout(props: LayoutNavigatorProps) {
  const {
    config,
    frames,
    current,
    denied,
    parentFocused,
    layout,
    paramDefaults,
    state,
    entry,
    screenKey,
    scope,
  } = useLayoutNavigator(props)
  const { navigation } = useAppRuntime()
  const getOverrides = useCallback(
    () => navigation.getScreenOptions(layout?.file),
    [navigation, layout?.file],
  )
  const overrides = useSyncExternalStore(
    navigation.subscribeOptions,
    getOverrides,
    getOverrides,
  )
  const { screenOptions } = props
  const defaults = useMemo(
    () => optionsWithHeader(screenOptions, config.controls),
    [screenOptions, config.controls],
  )

  const buildScreen = useCallback(
    (frame: StackFrame, isFocused: boolean): ScreenEntry | undefined => {
      if (config.denied.has(frame.name)) return undefined
      const { href } = frame.entry.location
      const screen = config.screens.get(frame.name)
      const initialParams =
        screen?.initialParams === undefined
          ? paramDefaults
          : routeParamsWithDefaults(screen.initialParams, paramDefaults)
      const params = routeParamsWithDefaults(frame.entry.location.params, initialParams)
      const resolved = resolveScreenOptions(defaults, screen?.options, frame.name, params)
      const { zoom } = frame.entry
      // uikit runs its own zoom; other hosts read screen.zoom
      const baseOptions: ScreenOptions =
        zoom && resolved.preferredTransition === undefined
          ? { ...resolved, preferredTransition: { type: 'zoom', sourceIdentifier: zoom } }
          : resolved
      const override = overrides.get(frame.key)
      const options = override ? { ...baseOptions, ...override } : baseOptions
      const info = { name: frame.name, params, href, isFocused, options }
      return {
        key: String(frame.key),
        ...info,
        listeners: screen?.listeners,
        onNativeHandle: screen?.onNativeHandle,
        zoom,
        element: (
          <RouteView
            entry={frame.entry}
            chain={frame.chain}
            depth={frame.depth}
            screenKey={frame.key}
            focused={isFocused}
            paramDefaults={initialParams}
            screen={info}
          />
        ),
      }
    },
    [config, defaults, paramDefaults, overrides],
  )

  const value = useMemo(() => {
    const screens = frames.flatMap((frame) => {
      const built = buildScreen(frame, frame === current && parentFocused)
      return built ? [built] : []
    })
    const focused = screens.at(-1)
    return focused ? { screens, focused } : undefined
  }, [frames, buildScreen, current, parentFocused])

  return {
    value: denied ? undefined : value,
    config,
    frames,
    layout,
    navigation,
    state,
    entry,
    screenKey,
    scope,
    parentFocused,
    buildScreen,
  }
}

interface StackLayoutProps extends LayoutNavigatorProps {
  /** iOS. Receives the borrowed UINavigationController after mount and null when the stack detaches. */
  onNativeHandle?: NativeHandleCallback<UINavigationController>
}

function useStackHost(
  props: StackLayoutProps,
  {
    value,
    config,
    frames,
    layout,
    navigation,
    state,
    entry,
    screenKey,
    scope,
    parentFocused,
    buildScreen,
  }: ReturnType<typeof useStackLayout>,
) {
  const Host = useContext(StackHostContext)
  const adoptionEnabled = useContext(TabStackAdoptionEnabledContext) && Host !== undefined
  const nestedTabStack = useContext(NestedTabStackContext)
  const ownsNestedTabStack =
    adoptionEnabled &&
    nestedTabStack !== undefined &&
    scope !== null &&
    scope.depth === nestedTabStack.tabDepth &&
    scope.chain[scope.depth]?.file === nestedTabStack.tabLayoutFile

  const [registeredTabs, setRegisteredTabs] = useState<
    { frameKey: number; layout: RouteModule } | undefined
  >(undefined)
  const [probedLayouts, setProbedLayouts] = useState<ReadonlySet<string>>(() => new Set())

  const registerTabsLayout = useCallback((frameKey: number, tabsLayout: RouteModule) => {
    setRegisteredTabs((current) =>
      current &&
      current.frameKey === frameKey &&
      current.layout.file === tabsLayout.file &&
      current.layout.pattern === tabsLayout.pattern
        ? current
        : { frameKey, layout: tabsLayout },
    )
    return () => {
      setRegisteredTabs((current) =>
        current &&
        current.frameKey === frameKey &&
        current.layout.file === tabsLayout.file
          ? undefined
          : current,
      )
    }
  }, [])

  const staysInParentStack = useCallback(
    (candidate: typeof entry, name: string) => {
      if (!candidate) return false
      const screen = config.screens.get(name)
      const defaults = optionsWithHeader(props.screenOptions, config.controls)
      const params = routeParamsWithDefaults(
        candidate.location.params,
        scope?.paramDefaults,
      )
      const resolved = resolveScreenOptions(defaults, screen?.options, name, params)
      const override = navigation.getScreenOptions(layout?.file).get(candidate.key)
      const presentation =
        typeof override?.presentation === 'string'
          ? override.presentation
          : resolved.presentation
      // a push, bar-hiding ones included, joins the active tab's stack as in uikit.
      return presentationType(presentation) !== undefined
    },
    [config, props.screenOptions, scope?.paramDefaults, navigation, layout?.file],
  )

  const partition = useMemo(() => {
    if (!adoptionEnabled || !registeredTabs || !layout || !entry) return undefined
    return partitionTabsStack(
      state,
      layout,
      entry,
      screenKey,
      registeredTabs.layout,
      staysInParentStack,
    )
  }, [
    adoptionEnabled,
    registeredTabs,
    layout,
    entry,
    screenKey,
    state,
    staysInParentStack,
  ])

  // on a cold deep link or restored stack whose root frame is an unprobed nested layout,
  // mount that root frame first so a child NativeTabs can register before any sibling pushes.
  const firstFrame = frames[0]
  const firstLayoutFile =
    firstFrame && firstFrame.depth < firstFrame.chain.length - 1
      ? firstFrame.chain[firstFrame.depth].file
      : undefined
  const awaitingTabsProbe =
    adoptionEnabled &&
    !registeredTabs &&
    firstLayoutFile !== undefined &&
    !probedLayouts.has(firstLayoutFile) &&
    frames.length > 1 &&
    frames.slice(1).some((frame) => !staysInParentStack(frame.entry, frame.name))

  useLayoutEffect(() => {
    if (!awaitingTabsProbe || !firstLayoutFile) return
    setProbedLayouts((previous) => {
      if (previous.has(firstLayoutFile)) return previous
      const next = new Set(previous)
      next.add(firstLayoutFile)
      return next
    })
  }, [awaitingTabsProbe, firstLayoutFile])

  const adopted = useMemo(() => {
    if (!partition || partition.tabsFrameIndex < 0) return undefined
    const hasScreenAboveTabs = partition.rootFrames.length > partition.tabsFrameIndex + 1
    const rootScreens = partition.rootFrames.flatMap((frame, index) => {
      const isFocused =
        index === partition.tabsFrameIndex
          ? !hasScreenAboveTabs && parentFocused
          : index === partition.rootFrames.length - 1 && parentFocused
      const built = buildScreen(frame, isFocused)
      return built ? [built] : []
    })
    const adoptedScreensByTab = new Map<string, ScreenEntry[]>()
    const allAdoptedScreens: ScreenEntry[] = []
    for (const [tabName, siblings] of partition.tabSiblingFrames) {
      const screens = siblings.flatMap((frame, index) => {
        const isFocused =
          !hasScreenAboveTabs &&
          parentFocused &&
          tabName === partition.activeTab &&
          index === siblings.length - 1
        const built = buildScreen(frame, isFocused)
        return built ? [built] : []
      })
      if (screens.length) {
        adoptedScreensByTab.set(tabName, screens)
        allAdoptedScreens.push(...screens)
      }
    }
    const focused = rootScreens.at(-1)
    if (!focused) return undefined
    return {
      value: { screens: rootScreens, focused },
      allScreens: [...rootScreens, ...allAdoptedScreens],
      adoptedScreensByTab,
    }
  }, [partition, parentFocused, buildScreen])

  const dismissAdopted = useCallback(
    (tabName: string, targetScreenKey: string, completedNatively: boolean) => {
      if (!partition || !registeredTabs) return
      const siblings = partition.tabSiblingFrames.get(tabName) ?? []
      const siblingIndex = siblings.findIndex(
        (frame) => String(frame.key) === targetScreenKey,
      )
      if (siblingIndex >= 0) {
        const removed = siblings.slice(siblingIndex + 1)
        if (!removed.length) return
        const removedKeys = new Set<number>()
        for (const frame of removed) {
          removedKeys.add(frame.key)
          removedKeys.add(frame.entry.tabEntryKey ?? frame.entry.key)
        }
        navigation.dismissTabEntries(
          removedKeys,
          siblings[siblingIndex].entry,
          completedNatively,
        )
        return
      }
      const snapshot = navigation.getSnapshot()
      const activeEntries = snapshot.entries.slice(0, snapshot.index + 1)
      const numericTarget = Number(targetScreenKey)
      let targetEntry = activeEntries.findLast(
        (candidate) =>
          candidate.key === numericTarget ||
          (candidate.tabEntryKey ?? candidate.key) === numericTarget,
      )
      if (!targetEntry) {
        const currentParams =
          snapshot.entries[snapshot.index]?.location.match?.params ?? {}
        targetEntry = activeEntries.findLast(
          (candidate) =>
            layoutScreenAtLocation(
              registeredTabs.layout,
              candidate.location,
              currentParams,
            ) === tabName,
        )
      }
      if (!targetEntry) return
      const removedKeys = new Set<number>()
      for (const frame of siblings) {
        removedKeys.add(frame.key)
        removedKeys.add(frame.entry.tabEntryKey ?? frame.entry.key)
      }
      const targetPos = activeEntries.indexOf(targetEntry)
      const currentParams = snapshot.entries[snapshot.index]?.location.match?.params ?? {}
      for (let i = targetPos + 1; i < activeEntries.length; i++) {
        const candidate = activeEntries[i]
        if (
          layoutScreenAtLocation(
            registeredTabs.layout,
            candidate.location,
            currentParams,
          ) === tabName
        ) {
          removedKeys.add(candidate.key)
          removedKeys.add(candidate.tabEntryKey ?? candidate.key)
        }
      }
      navigation.dismissTabEntries(removedKeys, targetEntry, completedNatively)
    },
    [partition, registeredTabs, navigation],
  )

  const dismissTabToRoot = useCallback(
    (tabName: string) => {
      const siblings = partition?.tabSiblingFrames.get(tabName)
      if (!siblings?.length) return
      const keys = new Set<number>()
      for (const frame of siblings) {
        keys.add(frame.key)
        keys.add(frame.entry.tabEntryKey ?? frame.entry.key)
      }
      navigation.discardInactiveTabEntries(keys)
    },
    [partition, navigation],
  )

  const parentTabStackValue = useMemo<ParentTabStack | undefined>(() => {
    if (!adoptionEnabled) return undefined
    return {
      tabsLayoutFile: registeredTabs?.layout.file,
      activeTab: partition?.activeTab,
      tabActiveEntry: partition?.tabActiveEntry ?? emptyEntryMap,
      adoptedScreensByTab: adopted?.adoptedScreensByTab ?? emptyAdoptedMap,
      registerTabsLayout,
      dismissAdopted,
      dismissTabToRoot,
    }
  }, [
    adoptionEnabled,
    registeredTabs?.layout.file,
    partition?.activeTab,
    partition?.tabActiveEntry,
    adopted?.adoptedScreensByTab,
    registerTabsLayout,
    dismissAdopted,
    dismissTabToRoot,
  ])

  const nestedCombined = useMemo(() => {
    if (!ownsNestedTabStack || !nestedTabStack || !value) return undefined
    const adoptedScreens = nestedTabStack.adoptedScreens
    if (!adoptedScreens.length) return value
    const ownScreens = frames.flatMap((frame) => {
      const built = buildScreen(frame, false)
      return built ? [built] : []
    })
    const screens = [...ownScreens, ...adoptedScreens]
    const focused = screens.at(-1)
    return focused ? { screens, focused } : value
  }, [ownsNestedTabStack, nestedTabStack, value, frames, buildScreen])

  const effectiveValue = useMemo(
    () =>
      awaitingTabsProbe
        ? value && { screens: [value.screens[0]], focused: value.screens[0] }
        : (adopted?.value ?? nestedCombined ?? value),
    [awaitingTabsProbe, value, adopted?.value, nestedCombined],
  )
  const activeFrames = partition?.rootFrames ?? frames
  const [staged, setStaged] = useState(navigation.getStagedCard)
  useLayoutEffect(() => {
    if (process.env.VXRN_PLATFORM !== 'ios' || scope?.depth !== 0) return
    return navigation.subscribeStagedCard(() => {
      startTransition(() => setStaged(navigation.getStagedCard()))
    })
  }, [navigation, scope?.depth])
  const stagedFrame =
    layout && scope?.depth === 0 && staged
      ? stackFrames(state, layout, staged.entry)[0]
      : undefined
  const stagedScreen =
    stagedFrame &&
    !effectiveValue?.screens.some((screen) => screen.key === String(stagedFrame.key))
      ? buildScreen(stagedFrame, false)
      : undefined
  return {
    Host,
    effectiveValue,
    activeFrames,
    parentTabStackValue,
    nestedTabStack: ownsNestedTabStack ? nestedTabStack : undefined,
    listenerScreens: adopted?.allScreens ?? value?.screens,
    stagedCard:
      stagedScreen && staged
        ? { screen: stagedScreen, active: staged.active }
        : undefined,
  }
}

const useOptionalStackHost =
  process.env.ONE_PLATFORM === 'web' ? () => undefined : useStackHost

function LayoutStack(props: StackLayoutProps) {
  const stack = useStackLayout(props)
  const { value, config, frames, navigation } = stack
  const host = useOptionalStackHost(props, stack)
  const effectiveValue = host?.effectiveValue ?? value
  const dismissContext = {
    activeFrames: host?.activeFrames ?? frames,
    nestedTabStack: host?.nestedTabStack,
    navigation,
  }
  const dismissContextRef = useRef(dismissContext)
  useLayoutEffect(() => {
    dismissContextRef.current = dismissContext
  })

  const dismissTo = useCallback((key: string, completedNatively?: boolean) => {
    const current = dismissContextRef.current
    if (current.nestedTabStack?.adoptedScreens.length) {
      current.nestedTabStack.dismissAdopted(key, completedNatively === true)
      return
    }
    const frame = current.activeFrames.find((frame) => String(frame.key) === key)
    if (!frame) return
    const { entries, index } = current.navigation.getSnapshot()
    const target = entries.indexOf(frame.entry)
    if (target < 0 || target >= index) return
    if (completedNatively) current.navigation.completeNativeDismiss(index - target)
    else current.navigation.dismiss(index - target)
  }, [])

  if (!effectiveValue) return null

  const Host = host?.Host
  const parentTabStackValue = host?.parentTabStackValue
  const listenerScreens = host?.listenerScreens ?? effectiveValue.screens

  const hostElement = Host ? (
    <Host
      {...effectiveValue}
      stagedCard={host?.stagedCard}
      dismissTo={dismissTo}
      onNativeHandle={props.onNativeHandle}
    />
  ) : config.custom.length ? (
    config.custom
  ) : (
    <WebStackScreens screens={effectiveValue.screens} dismissTo={dismissTo} />
  )

  return (
    <NavigatorScreensContext value={effectiveValue}>
      <NavigatorScreenListeners screens={listenerScreens} />
      {parentTabStackValue ? (
        <ParentTabStackContext value={parentTabStackValue}>
          {hostElement}
        </ParentTabStackContext>
      ) : (
        hostElement
      )}
    </NavigatorScreensContext>
  )
}

const emptyEntryMap = new Map<string, never>()
const emptyAdoptedMap = new Map<string, readonly ScreenEntry[]>()

export function WebToolbarItems({
  screen,
  canGoBack = false,
}: {
  screen: ScreenEntry
  canGoBack?: boolean
}) {
  const { options } = screen
  if (options.headerShown === false) return null
  const context = { canGoBack, tintColor: options.headerTintColor ?? 'currentColor' }
  const items = [
    ...(options.unstable_headerLeftItems?.(context) ?? []),
    ...(options.unstable_headerRightItems?.(context) ?? []),
  ].filter(
    (item): item is Extract<HeaderItem, { type: 'picker' | 'button' }> =>
      item.type === 'picker' || item.type === 'button',
  )
  if (!items.length) return null
  return (
    <div
      style={{
        display: 'flex',
        justifyContent: 'flex-end',
        flexShrink: 0,
        gap: 8,
        padding: 8,
      }}
    >
      {items.map((item, group) =>
        item.type === 'button' ? (
          <button
            key={group + '-' + item.label}
            type="button"
            aria-label={item['aria-label']}
            data-testid={item.identifier}
            disabled={item.disabled}
            onClick={item.onClick}
            style={{
              font: 'inherit',
              padding: '4px 12px',
              color: typeof item.tintColor === 'string' ? item.tintColor : 'inherit',
              border: 0,
              borderRadius: 8,
              backgroundColor: 'color-mix(in srgb, CanvasText 12%, Canvas)',
            }}
          >
            {item.label}
          </button>
        ) : (
          <div
            key={group + '-' + item.identifier}
            role="group"
            style={{
              display: 'inline-flex',
              borderRadius: 8,
              padding: 2,
              backgroundColor: 'color-mix(in srgb, CanvasText 12%, Canvas)',
            }}
          >
            {item.items.map(({ label, disabled, onClick }, index) => (
              <button
                key={index + '-' + label}
                type="button"
                aria-pressed={index === item.selectedIndex}
                disabled={disabled}
                onClick={onClick}
                style={{
                  font: 'inherit',
                  padding: '4px 12px',
                  color: 'inherit',
                  border: 0,
                  borderRadius: 6,
                  backgroundColor:
                    index === item.selectedIndex ? 'Canvas' : 'transparent',
                }}
              >
                {label}
              </button>
            ))}
          </div>
        ),
      )}
    </div>
  )
}

export function WebStackScreens({
  screens,
  dismissTo,
}: {
  screens: ScreenEntry[]
  dismissTo(key: string): void
}) {
  const top = screens.at(-1)
  const subtitle = top?.isFocused ? top.options.headerSubtitle : undefined
  const title =
    typeof top?.options.headerTitle === 'string'
      ? top.options.headerTitle
      : top?.options.title
  useLayoutEffect(() => {
    if (
      !subtitle ||
      typeof document === 'undefined' ||
      typeof document.title !== 'string'
    )
      return
    const previous = document.title
    const next = [title ?? previous, subtitle].filter(Boolean).join(' – ')
    document.title = next
    return () => {
      if (document.title === next) document.title = previous
    }
  }, [title, subtitle])
  const zoomed = top?.zoom ? top : undefined
  const stacked = zoomed ? screens.slice(0, -1) : screens
  const baseIndex = stacked.findLastIndex(
    ({ options }) => !presentationType(options.presentation),
  )
  const base = stacked[baseIndex]
  return (
    <>
      {base && base === top && (
        <WebToolbarItems screen={base} canGoBack={baseIndex > 0} />
      )}
      {base && (
        <NavigatorScreens
          screens={stacked.slice(0, baseIndex + 1)}
          focused={base}
          inactive="unmount"
        />
      )}
      {stacked.slice(baseIndex + 1).map((screen, index) => (
        <PresentationScreen
          key={screen.key}
          screen={screen}
          dismiss={() => {
            const previous = screens[baseIndex + index]
            if (previous) dismissTo(previous.key)
          }}
        />
      ))}
      <ZoomLayers screen={zoomed} screens={screens} />
    </>
  )
}

export const Stack = /* @__PURE__ */ Object.assign(LayoutStack, {
  Screen,
  Protected,
  Header: StackHeader,
  SearchBar: StackSearchBar,
  Toolbar: StackToolbar,
})

export type StackScreenOptions = UIKitStackOptions & ScreenOptions
export type { ScreenProps as StackScreenProps }
