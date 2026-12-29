import {
  useCallback,
  useContext,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactNode,
} from 'react'
import { navigationView } from './hooks'
import {
  routeParamsWithDefaults,
  type Entry,
  type Location,
  type Navigation,
  type NavigationEvent,
} from './navigation'
import { RouteView, useAppRuntime, useRouteScope } from './routeContext'
import { NavigatorScreensContext, type ScreenSet } from './routeRenderContext'
import {
  NavigatorScreenListeners,
  NavigatorScreens,
  Protected,
  Screen,
  resolveScreenOptions,
  useLayoutNavigator,
  type LayoutNavigatorProps,
  type ScreenEntry,
  type NavigatorScreen,
  type ScreenOptions,
  type ScreenProps,
} from './Stack'
import {
  layoutScreenAtLocation,
  layoutScreens,
  routeChain,
  stackFrames,
  type StackFrame,
} from './stackState'
import { TabsHostContext } from './tabsHostContext'
import { ParentTabStackContext } from './tabStackAdoption'
import { WebTabsHost } from './webTabsHost'
import type { UITabBarController } from '../../native/apple/sdk/ios-types/UIKit'
import type { NativeHandleCallback } from '../platform/nativeHandle.ios'
import type { TabsScreenOptions } from './tabOptions'
import type { RouteModule } from '@one/route-manifest'

export interface TabsHostProps extends ScreenSet {
  visited: ScreenEntry[]
  select(name: string, immediate?: boolean): void
  // the href each tab bar item opens
  targets: ReadonlyMap<string, string>
  tabForLocation(location: Location): string | undefined
  onNativeHandle?: NativeHandleCallback<UITabBarController>
  compactTabNames?: readonly string[]
  adoptedScreensByTab?: ReadonlyMap<string, readonly ScreenEntry[]>
  dismissAdopted?(
    tabName: string,
    targetScreenKey: string,
    completedNatively: boolean,
  ): void
  tabsLayoutFile?: string
  onTabPress?(name: string): boolean
  // the layout's own bar, drawn where the platform's tab bar would be
  tabBar?: ReactNode
}

export interface TabBarRenderProps {
  /** The selected tab's name. */
  selectedTab: string
  /** Selects a tab as a press on its tab bar item does, running its tabPress listeners first. */
  selectTab(name: string): void
}

interface TabsLayoutProps extends LayoutNavigatorProps<TabsScreenOptions> {
  /** iOS 18+. The visible tab names a compact-width tab bar shows; omitted shows every tab. */
  compactTabNames?: readonly string[]
  /** iOS. Receives the borrowed UITabBarController after mount and null when the tabs detach. */
  onNativeHandle?: NativeHandleCallback<UITabBarController>
  /** A bar drawn in place of the platform's tab bar. It hides and returns with pushed screens as the tab bar does. */
  tabBar?(props: TabBarRenderProps): ReactNode
}

export { TabsHostContext } from './tabsHostContext'

const emptyRouteChain: readonly RouteModule[] = []

// an action tab pushes its href when pressed, so it never selects
function tabOptions(options: ScreenOptions): ScreenOptions {
  return options.action === undefined
    ? options
    : { ...options, tabBarSelectionEnabled: false }
}

// without a native host, a screen joins its navigator on its first visit; on the
// web a tab with an explicit `lazy: false` joins once the page is idle, its route
// prepared first so mounting it hidden never suspends
export function useVisitedScreens(value: ScreenSet | undefined, web = false) {
  const [visited, setVisited] = useState<ReadonlySet<string>>(() => new Set())
  const { navigation, preload } = useAppRuntime()
  const webScreens = web ? value?.screens : undefined
  useEffect(() => {
    const eager = webScreens?.filter(
      ({ key, options }) => options.lazy === false && !visited.has(key),
    )
    if (!eager?.length) return
    let cancelled = false
    const warm = () => {
      for (const { key, href } of eager) {
        const location = navigation.resolve(href)
        if (!location?.match) continue
        void preload(location, 'prefetch').then(() => {
          if (!cancelled) setVisited((current) => new Set(current).add(key))
        }, console.error)
      }
    }
    if (!('requestIdleCallback' in window)) {
      const timer = setTimeout(warm, 200)
      return () => {
        cancelled = true
        clearTimeout(timer)
      }
    }
    const idle = requestIdleCallback(warm)
    return () => {
      cancelled = true
      cancelIdleCallback(idle)
    }
  }, [webScreens, visited, navigation, preload])
  if (!value) return []
  const { screens, focused } = value
  if (!visited.has(focused.key)) setVisited(new Set(visited).add(focused.key))
  return screens.filter((screen) => screen === focused || visited.has(screen.key))
}

export function useTabLayout(props: LayoutNavigatorProps, native = false) {
  const { config, current, denied, frames, layout, parentFocused, paramDefaults } =
    useLayoutNavigator(props)
  const { navigation } = useAppRuntime()
  const parentTabStack = useContext(ParentTabStackContext)
  const adoptedActiveTab =
    native && parentTabStack && parentTabStack.tabsLayoutFile === layout?.file
      ? parentTabStack.activeTab
      : undefined
  const [provisionalEntries] = useState(() => new Map<string, Entry>())
  const tabs = useMemo(() => {
    if (!layout || !current || denied) return null

    const latest = new Map<string, StackFrame>()
    for (const frame of frames) {
      const first = native && latest.get(frame.name)
      latest.set(frame.name, first ? { ...frame, key: first.key } : frame)
    }
    const activeTabName = adoptedActiveTab ?? current.name
    const params = current.entry.location.match?.params ?? {}
    const locations = layoutScreens(navigation.getSnapshot().routes, layout, params)
    const names = new Set([
      ...config.screens.keys(),
      ...locations.keys(),
      ...latest.keys(),
    ])
    const targets = new Map<string, string>()
    const screens = [...names].flatMap((name): ScreenEntry[] => {
      const frame = latest.get(name)
      const href = frame?.entry.location.href ?? locations.get(name)
      if (config.denied.has(name)) return []
      const screen = config.screens.get(name)
      if (href === undefined) {
        if (!screen) return []
        const actionOptions = tabOptions(
          resolveScreenOptions(props.screenOptions, screen.options, name, {}),
        )
        if (actionOptions.tabBarSelectionEnabled !== false || actionOptions.href === null)
          return []
        let actionEntry = provisionalEntries.get(name)
        if (!actionEntry) {
          actionEntry = navigation.provisionalEntry(current.entry.location)
          provisionalEntries.set(name, actionEntry)
        }
        const action = {
          key: name,
          name,
          params: {},
          href: typeof actionOptions.action === 'string' ? actionOptions.action : '',
          isFocused: false,
          options: actionOptions,
        }
        return [
          {
            ...action,
            listeners: screen.listeners,
            element: (
              <RouteView
                entry={actionEntry}
                chain={emptyRouteChain}
                depth={0}
                focused={false}
                screen={action}
              />
            ),
          },
        ]
      }
      const location = frame?.entry.location ?? navigation.resolve(href)
      const match = location?.match
      if (!location || !match) return []
      const initialParams =
        screen?.initialParams === undefined
          ? paramDefaults
          : routeParamsWithDefaults(screen.initialParams, paramDefaults)
      const params = routeParamsWithDefaults(location.params, initialParams)
      const options = tabOptions(
        resolveScreenOptions(props.screenOptions, screen?.options, name, params),
      )
      const isFocused = name === activeTabName && parentFocused
      const chain = frame?.chain ?? routeChain(match.route)
      let entry = frame?.entry ?? provisionalEntries.get(name)
      if (!entry || entry.location.href !== location.href) {
        entry = navigation.provisionalEntry(location)
        provisionalEntries.set(name, entry)
      }
      const target = options.href ?? undefined
      if (options.href !== null) targets.set(name, target ?? href)
      const tab = {
        key: name,
        name,
        params,
        href: target ?? location.pathname + location.search + location.hash,
        isFocused,
        options,
      }
      return [
        {
          ...tab,
          listeners: screen?.listeners,
          element: (
            <RouteView
              entry={entry}
              chain={chain}
              depth={frame?.depth ?? current.depth}
              screenKey={frame?.key}
              focused={isFocused}
              paramDefaults={initialParams}
              screen={tab}
            />
          ),
        },
      ]
    })
    const focused =
      screens.find((screen) => screen.name === activeTabName) ??
      screens.find((screen) => screen.name === current.name)
    if (!focused) return null
    const tabForLocation = (location: Location) => {
      const name = layoutScreenAtLocation(layout, location, params)
      if (name !== undefined && targets.has(name)) return name
    }
    return { value: { screens, focused }, targets, latest, tabForLocation }
  }, [
    native,
    adoptedActiveTab,
    config,
    current,
    denied,
    frames,
    layout,
    navigation,
    parentFocused,
    paramDefaults,
    provisionalEntries,
    props.screenOptions,
  ])
  return { tabs, custom: config.custom, navigation, layout }
}

function dispatchTabPress(screen: ScreenEntry, navigation: Navigation) {
  const { chain, depth, entry, screenKey } = screen.element.props
  const key = screenKey ?? entry.key
  const level = Math.max(0, depth - 1)
  const listeners =
    typeof screen.listeners === 'function'
      ? screen.listeners({
          route: { key: String(key), name: screen.name, params: screen.params },
          navigation: navigationView(
            navigation,
            chain,
            level,
            level,
            key,
            screen.isFocused,
          ),
        })
      : screen.listeners
  const handler = listeners?.tabPress
  if (!handler) return false
  const event: NavigationEvent & { type: 'tabPress'; data: undefined } = {
    type: 'tabPress',
    data: undefined,
    target: screen.name,
    defaultPrevented: false,
    preventDefault() {
      event.defaultPrevented = true
    },
  }
  handler(event)
  return event.defaultPrevented === true
}

// the bar renders as its own component, so hooks in the layout's bar belong to it
function TabBar({
  render,
  ...props
}: TabBarRenderProps & { render(props: TabBarRenderProps): ReactNode }) {
  return render(props)
}

function LayoutTabs(props: TabsLayoutProps) {
  const host = useContext(TabsHostContext)
  const Host =
    host ??
    (host === null && (process.env.ONE_PLATFORM ?? 'web') === 'web'
      ? WebTabsHost
      : undefined)
  const parentTabStack = useContext(ParentTabStackContext)
  const scope = useRouteScope()
  const { tabs, custom, navigation, layout } = useTabLayout(
    props,
    Host !== undefined && !Host.web,
  )
  const visited = useVisitedScreens(tabs?.value, Host?.web === true)
  const previous = useRef<{ frame: StackFrame; shouldReset: boolean } | undefined>(
    undefined,
  )
  const adoption =
    parentTabStack && parentTabStack.tabsLayoutFile === layout?.file
      ? parentTabStack
      : undefined
  const selectTab = (name: string, immediate?: boolean) => {
    if (!tabs) return
    const restore = adoption?.tabActiveEntry.get(name) ?? tabs.latest.get(name)?.entry
    const href = restore?.location.href ?? tabs.targets.get(name)
    if (href !== undefined)
      void navigation.selectTab(href, restore, immediate).catch(console.error)
  }
  const latestTabs = useRef({ tabs, selectTab })
  useLayoutEffect(() => {
    latestTabs.current = { tabs, selectTab }
  })
  const firstTab = tabs?.value.screens.find((screen) =>
    tabs.targets.has(screen.name),
  )?.name
  // React Navigation's default firstRoute back: any other tab's root goes back to the first tab
  useLayoutEffect(() => {
    if (!layout || firstTab === undefined) return
    return navigation.registerTabsBack(layout, () => {
      const { tabs, selectTab } = latestTabs.current
      const active = tabs?.tabForLocation(navigation.entry().location)
      if (active === undefined || active === firstTab) return
      return () => selectTab(firstTab)
    })
  }, [navigation, layout, firstTab])
  const focused = tabs?.value.focused
  const activeFrame = focused ? tabs?.latest.get(focused.name) : undefined
  const scopeKey = scope?.screenKey ?? scope?.entry.key
  const registerTabsLayout = parentTabStack?.registerTabsLayout
  useLayoutEffect(() => {
    if (!Host || !registerTabsLayout || !layout || scopeKey === undefined) return
    return registerTabsLayout(scopeKey, layout)
  }, [Host, registerTabsLayout, layout, scopeKey])
  useLayoutEffect(() => {
    if (!Host || !focused?.isFocused || !activeFrame) return
    const departed = previous.current
    previous.current = {
      frame: activeFrame,
      shouldReset: focused.options.popToTopOnBlur === true,
    }
    if (!departed?.shouldReset || departed.frame.name === activeFrame.name) return
    const { frame } = departed
    if (parentTabStack && parentTabStack.tabsLayoutFile === layout?.file) {
      parentTabStack.dismissTabToRoot(frame.name)
    }
    if (frame.depth === frame.chain.length - 1) return
    const nested = stackFrames(
      navigation.getSnapshot(),
      frame.chain[frame.depth],
      frame.entry,
      frame.key,
    )
    if (nested.length > 1)
      navigation.discardInactiveTabEntries(new Set(nested.slice(1).map(({ key }) => key)))
  }, [Host, activeFrame, focused, navigation, parentTabStack, layout?.file])
  // runs the tab's tabPress listeners, then its action unless one prevented it
  const onTabPress = useCallback(
    (name: string) => {
      const screen = tabs?.value.screens.find((item) => item.name === name)
      if (!screen) return false
      const prevented = screen.listeners ? dispatchTabPress(screen, navigation) : false
      const { action } = screen.options
      if (!prevented && action !== undefined)
        void navigation.push(action).catch(console.error)
      return prevented
    },
    [tabs, navigation],
  )
  if (!tabs) return null
  const { value, tabForLocation, targets } = tabs
  const tabBar = props.tabBar && (
    <TabBar
      render={props.tabBar}
      selectedTab={value.focused.name}
      selectTab={(name) => {
        if (!onTabPress(name) && name !== value.focused.name) selectTab(name, true)
      }}
    />
  )
  return (
    <NavigatorScreensContext value={value}>
      <NavigatorScreenListeners screens={value.screens} />
      {Host && (!Host.web || !custom.length) ? (
        <Host
          {...value}
          visited={visited}
          tabForLocation={tabForLocation}
          targets={targets}
          onNativeHandle={props.onNativeHandle}
          compactTabNames={props.compactTabNames}
          adoptedScreensByTab={adoption?.adoptedScreensByTab}
          dismissAdopted={adoption?.dismissAdopted}
          tabsLayoutFile={layout?.file}
          onTabPress={onTabPress}
          select={selectTab}
          tabBar={tabBar}
        />
      ) : custom.length ? (
        custom
      ) : (
        <NavigatorScreens screens={visited} focused={value.focused} inactive="pause" />
      )}
    </NavigatorScreensContext>
  )
}

const TabsScreen: NavigatorScreen<TabsScreenOptions> = Screen

export const Tabs = /* @__PURE__ */ Object.assign(LayoutTabs, {
  Screen: TabsScreen,
  Protected,
})

export { Tabs as NativeTabs }

export type TabsScreenProps = ScreenProps<TabsScreenOptions>
