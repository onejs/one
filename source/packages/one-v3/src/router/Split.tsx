import {
  cloneElement,
  createContext,
  use,
  useCallback,
  useLayoutEffect,
  useMemo,
  useState,
  type ComponentType,
} from 'react'
import { layoutInstanceId } from './navigationLocation'
import {
  NavigatorScreensContext,
  SplitControlsContext,
  type ScreenSet,
  type SplitControls,
} from './routeRenderContext'
import { useOptionalSafeAreaFrame } from './safeArea'
import { SplitPathnameContext, splitRoot, type SplitRouteBinding } from './splitScope'
import {
  NavigatorScreenListeners,
  Protected,
  StackScreen,
  useStackLayout,
  type LayoutNavigatorProps,
  type ScreenEntry,
  type StackScreenOptions,
} from './Stack'
import { layoutScreenAtLocation, layoutScreens, routeChain } from './stackState'
import { WebSplitHost } from './webSplitHost'
import { compactWindowWidth, useCompactWebWindow } from './windowCompact'
import type { Entry, Navigation, NavigationOptions, NavigationTarget } from './navigation'
import type { StackFrame } from './stackState'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

type Column = 'sidebar' | 'content' | 'detail'
export type ColumnVisibility = 'automatic' | 'all' | 'doubleColumn' | 'detailOnly'

export interface SplitProps extends LayoutNavigatorProps<StackScreenOptions> {
  sidebar?: readonly string[] | string
  content?: string
  sidebarWidth?: { min?: number; ideal: number; max?: number }
  defaultColumnVisibility?: ColumnVisibility
  columnVisibility?: ColumnVisibility
  onColumnVisibilityChange?(visibility: ColumnVisibility): void
  preferredCompactColumn?: Column
}

export type SplitHostProps = ScreenSet &
  SplitControls & {
    stagedCard?: ScreenEntry
    sidebar: ScreenEntry[]
    focusedSidebar: ScreenEntry | undefined
    content: ScreenEntry | undefined
    detail: ScreenEntry[]
    compactColumn: Column
    sidebarWidth: SplitProps['sidebarWidth']
    preferredCompactColumn: Column
    /** the app sets which columns show, so it draws its own button for that. */
    controlsColumns: boolean
    dismissTo(key: string, completedNatively?: boolean): void
  }

export const SplitHostContext =
  /* @__PURE__ */ createContext<ComponentType<SplitProps>>(LayoutSplit)

type LatestSplitState = {
  layout: RouteModule
  params: RouteParams
  columnOf(name: string): Column
  layoutKey: string
  hrefByKey: ReadonlyMap<string, string>
  previousByKey: ReadonlyMap<string, string | undefined>
  dismissTo(key: string, completedNatively?: boolean): void
}

type SplitBindingStore = {
  setLatest(next: LatestSplitState | null, activeKeys?: ReadonlySet<string>): void
  getBinding(
    navigation: Pick<Navigation, 'resolve'>,
    column: Column,
    screenKey: string,
    initialHref: string,
    depth: number,
    hasBack: boolean,
    usedKeys: Set<string>,
  ): SplitRouteBinding
}

function createSplitBindingStore(): SplitBindingStore {
  let latest: LatestSplitState | null = null
  const bindings = new Map<string, SplitRouteBinding>()
  return {
    setLatest(next, activeKeys) {
      latest = next
      if (!activeKeys) {
        bindings.clear()
        return
      }
      for (const key of bindings.keys()) {
        if (!activeKeys.has(key)) bindings.delete(key)
      }
    },
    getBinding(navigation, column, screenKey, initialHref, depth, hasBack, usedKeys) {
      const bindingKey = `${column}:${screenKey}:${depth}:${hasBack ? 1 : 0}`
      usedKeys.add(bindingKey)
      let binding = bindings.get(bindingKey)
      if (!binding) {
        binding = {
          depth,
          detail: column === 'detail' ? true : undefined,
          options:
            column === 'detail'
              ? undefined
              : (href: NavigationTarget, options?: NavigationOptions) => {
                  if (!latest) return options
                  const location = navigation.resolve(
                    href,
                    latest.hrefByKey.get(screenKey) ?? initialHref,
                  )
                  const name =
                    location &&
                    layoutScreenAtLocation(latest.layout, location, latest.params)
                  return name !== undefined && latest.columnOf(name) === 'detail'
                    ? { ...options, [splitRoot]: latest.layoutKey }
                    : options
                },
          back: hasBack
            ? () => {
                const previousKey = latest?.previousByKey.get(screenKey)
                if (previousKey) latest?.dismissTo(previousKey)
              }
            : undefined,
        }
        bindings.set(bindingKey, binding)
      }
      return binding
    },
  }
}

const defaultSidebar = ['index']

function SplitRoot(props: SplitProps) {
  const Layout = use(SplitHostContext)
  return <Layout {...props} />
}

export function LayoutSplit(
  props: SplitProps & {
    Host?: ComponentType<SplitHostProps>
    collapsed?: boolean
  },
) {
  const {
    content: contentName,
    initialRouteName,
    sidebar: sidebarProp,
    preferredCompactColumn: compactPreference,
    columnVisibility: controlled,
    onColumnVisibilityChange,
  } = props
  const {
    value,
    stagedCard,
    config,
    frames,
    layout,
    navigation,
    state,
    scope,
    parentFocused,
    buildScreen,
  } = useStackLayout(props)
  const { Host = WebSplitHost, collapsed: hostCollapsed } = props
  const hasMediaQueries = typeof globalThis.window?.matchMedia === 'function'
  const webCollapsed = useCompactWebWindow(hostCollapsed === undefined && hasMediaQueries)
  const frame = useOptionalSafeAreaFrame(hostCollapsed === undefined && !hasMediaQueries)
  const width = hostCollapsed !== undefined || hasMediaQueries ? 0 : frame.width
  const collapsed =
    hostCollapsed ??
    (hasMediaQueries ? webCollapsed : width > 0 && width < compactWindowWidth)
  const [uncontrolled, setUncontrolled] = useState(
    () => props.defaultColumnVisibility ?? 'automatic',
  )
  const [columnEntries] = useState(
    () => new Map<string, { entry: Entry; chain: readonly RouteModule[] }>(),
  )
  const [bindingStore] = useState(createSplitBindingStore)
  const columnVisibility = controlled ?? uncontrolled
  const setColumnVisibility = useCallback(
    (visibility: ColumnVisibility) => {
      if (visibility === columnVisibility) return
      if (controlled === undefined) setUncontrolled(visibility)
      onColumnVisibilityChange?.(visibility)
    },
    [columnVisibility, controlled, onColumnVisibilityChange],
  )
  const toggleSidebar = useCallback(
    () =>
      setColumnVisibility(
        columnVisibility === 'detailOnly' ||
          (contentName !== undefined && columnVisibility === 'doubleColumn')
          ? 'all'
          : contentName
            ? 'doubleColumn'
            : 'detailOnly',
      ),
    [columnVisibility, contentName, setColumnVisibility],
  )
  const model = useMemo(() => {
    if (!value || !layout || !scope) return null

    const sidebarNames =
      typeof sidebarProp === 'string' ? [sidebarProp] : (sidebarProp ?? defaultSidebar)
    const columnOf = (name: string): Column =>
      sidebarNames.includes(name)
        ? 'sidebar'
        : name === contentName
          ? 'content'
          : 'detail'
    const current = frames.at(-1)!
    const currentColumn = columnOf(current.name)
    const params = current.entry.location.match?.params ?? {}
    const layoutKey = layoutInstanceId(layout, params)
    const targets = layoutScreens(state.routes, layout, params)

    const lastSidebar = frames.findLast((frame) => columnOf(frame.name) === 'sidebar')
    const availableSidebars = sidebarNames.filter(
      (name) =>
        !config.denied.has(name) &&
        (targets.has(name) || frames.some((candidate) => candidate.name === name)),
    )
    const focusedSidebarName =
      (lastSidebar && availableSidebars.includes(lastSidebar.name)
        ? lastSidebar.name
        : undefined) ??
      (initialRouteName && availableSidebars.includes(initialRouteName)
        ? initialRouteName
        : undefined) ??
      availableSidebars[0]
    const visibleSidebar =
      !collapsed &&
      columnVisibility !== 'detailOnly' &&
      (!contentName || columnVisibility !== 'doubleColumn')
    const visibleContent = !collapsed && columnVisibility !== 'detailOnly'

    const buildColumn = (name: string, kind: 'sidebar' | 'content') => {
      if (config.denied.has(name)) return
      const frame = frames.findLast((candidate) => candidate.name === name)
      const existing = columnEntries.get(name)
      const location =
        frame?.entry.location ??
        (targets.has(name) ? navigation.resolve(targets.get(name)!) : undefined)
      if (!location?.match) return
      const stored = existing ?? {
        entry: frame?.entry ?? navigation.provisionalEntry(location),
        chain: frame?.chain ?? routeChain(location.match.route),
      }
      if (!existing) columnEntries.set(name, stored)
      const column: StackFrame = frame
        ? { ...frame, key: stored.entry.key }
        : {
            key: stored.entry.key,
            name,
            entry: stored.entry,
            chain: stored.chain,
            depth: scope.depth + 1,
          }
      const isFocused =
        parentFocused &&
        (collapsed
          ? current.name === name
          : kind === 'sidebar'
            ? visibleSidebar && name === focusedSidebarName
            : visibleContent)
      return buildScreen(column, isFocused)
    }

    const sidebar = sidebarNames.flatMap((name) => {
      const screen = buildColumn(name, 'sidebar')
      return screen ? [screen] : []
    })
    const focusedSidebar =
      sidebar.find((screen) => screen.name === focusedSidebarName) ?? sidebar[0]
    const content =
      contentName && contentName !== focusedSidebar?.name
        ? buildColumn(contentName, 'content')
        : undefined
    const lastColumn = frames.findLastIndex((frame) => columnOf(frame.name) !== 'detail')
    const selectedRoot = frames.findLastIndex(
      (frame) => frame.entry.splitRoot === layoutKey,
    )
    const detail =
      currentColumn === 'detail'
        ? value.screens.filter((screen) => {
            const index = frames.findIndex((frame) => String(frame.key) === screen.key)
            return (
              index > lastColumn &&
              index >= selectedRoot &&
              columnOf(screen.name) === 'detail'
            )
          })
        : []
    const preferredCompactColumn = compactPreference ?? 'sidebar'
    const compactColumn =
      collapsed &&
      currentColumn === 'sidebar' &&
      current.name === focusedSidebar?.name &&
      frames.length === 1 &&
      preferredCompactColumn === 'content' &&
      content
        ? 'content'
        : currentColumn
    const screenSequence = [
      ...(focusedSidebar ? [focusedSidebar] : []),
      ...(content && compactColumn !== 'sidebar' ? [content] : []),
      ...detail,
    ]
    const focused =
      compactColumn === 'detail'
        ? detail.at(-1)
        : compactColumn === 'content'
          ? content
          : focusedSidebar
    if (!focused) return null
    const all = [...sidebar, ...(content ? [content] : []), ...detail]

    const dismissTo = (key: string, completedNatively = false) => {
      const target = all.find((screen) => screen.key === key)
      if (!target) return
      const snapshot = navigation.getSnapshot()
      const prior = snapshot.entries.slice(0, snapshot.index)
      const index = prior.findLastIndex(
        (entry) => String(entry.key) === key || entry.location.href === target.href,
      )
      if (index < 0) {
        void navigation.replace(target.href).catch(console.error)
      } else if (completedNatively) {
        navigation.completeNativeDismiss(snapshot.index - index)
      } else {
        navigation.dismiss(snapshot.index - index)
      }
    }

    const hrefByKey = new Map<string, string>()
    const previousByKey = new Map<string, string | undefined>()
    for (let index = 0; index < screenSequence.length; index++) {
      const screen = screenSequence[index]!
      previousByKey.set(screen.key, screenSequence[index - 1]?.key)
    }
    for (const screen of all) hrefByKey.set(screen.key, screen.href)

    const activeBindingKeys = new Set<string>()
    const wrapColumn = (screen: ScreenEntry, column: Column): ScreenEntry => {
      const depth = screen.element.props.depth
      const hasBack = previousByKey.get(screen.key) !== undefined
      const binding = bindingStore.getBinding(
        navigation,
        column,
        screen.key,
        screen.href,
        depth,
        hasBack,
        activeBindingKeys,
      )
      return {
        ...screen,
        element: cloneElement(screen.element, { splitColumn: binding }),
      }
    }

    const wrappedSidebar = sidebar.map((screen) => wrapColumn(screen, 'sidebar'))
    const wrappedContent = content && wrapColumn(content, 'content')
    const wrappedDetail = detail.map((screen) => wrapColumn(screen, 'detail'))
    const wrappedFocusedSidebar = wrappedSidebar.find(
      (screen) => screen.key === focusedSidebar?.key,
    )
    const screens = [
      ...(wrappedFocusedSidebar ? [wrappedFocusedSidebar] : []),
      ...(wrappedContent && compactColumn !== 'sidebar' ? [wrappedContent] : []),
      ...wrappedDetail,
    ]
    const controls = { collapsed, columnVisibility, setColumnVisibility, toggleSidebar }
    const navigator: ScreenSet = {
      screens,
      focused: screens.find((screen) => screen.key === focused.key) ?? focused,
    }
    return {
      split: {
        ...navigator,
        ...controls,
        stagedCard:
          collapsed && stagedCard && columnOf(stagedCard.name) === 'detail'
            ? wrapColumn(stagedCard, 'detail')
            : undefined,
      },
      controls,
      navigator,
      all,
      wrappedSidebar,
      wrappedFocusedSidebar,
      wrappedContent,
      wrappedDetail,
      compactColumn,
      preferredCompactColumn,
      dismissTo,
      currentPathname: current.entry.location.pathname,
      activeBindingKeys,
      latest: {
        layout,
        params,
        columnOf,
        layoutKey,
        hrefByKey,
        previousByKey,
        dismissTo,
      },
    }
  }, [
    value,
    stagedCard,
    layout,
    scope,
    frames,
    config.denied,
    sidebarProp,
    contentName,
    initialRouteName,
    compactPreference,
    navigation,
    state.routes,
    parentFocused,
    buildScreen,
    columnEntries,
    bindingStore,
    collapsed,
    columnVisibility,
    setColumnVisibility,
    toggleSidebar,
  ])
  useLayoutEffect(() => {
    bindingStore.setLatest(model?.latest ?? null, model?.activeBindingKeys)
  })
  if (!model) return null
  const {
    split,
    controls,
    navigator,
    all,
    wrappedSidebar,
    wrappedFocusedSidebar,
    wrappedContent,
    wrappedDetail,
    compactColumn,
    preferredCompactColumn,
    dismissTo,
    currentPathname,
  } = model
  return (
    <SplitPathnameContext value={currentPathname}>
      <SplitControlsContext value={controls}>
        <NavigatorScreensContext value={navigator}>
          <NavigatorScreenListeners screens={all} />
          <Host
            {...split}
            sidebar={wrappedSidebar}
            focusedSidebar={wrappedFocusedSidebar}
            content={wrappedContent}
            detail={wrappedDetail}
            compactColumn={compactColumn}
            sidebarWidth={props.sidebarWidth}
            preferredCompactColumn={preferredCompactColumn}
            controlsColumns={controlled !== undefined}
            dismissTo={dismissTo}
          />
        </NavigatorScreensContext>
      </SplitControlsContext>
    </SplitPathnameContext>
  )
}

export const Split = /* @__PURE__ */ Object.assign(SplitRoot, {
  Screen: StackScreen,
  Protected,
})
