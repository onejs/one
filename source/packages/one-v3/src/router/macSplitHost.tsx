import { MacSplitContainer } from '@one/runtime/macos/split-container'
import { useMacWindowLayoutWidth } from '@one/runtime/macos/window-root'
import { use, useContext, useLayoutEffect } from 'react'
import { AppKitNavigatorScreens, AppKitStackHost, headerItems } from './macStackHost'
import { MacTabsSplitContext } from './macTabsHost'
import { useAppRuntime } from './routeContext'
import { useRouteScope } from './routeRenderContext'
import { useOptionalSafeAreaFrame } from './safeArea'
import { LayoutSplit, type SplitHostProps, type SplitProps } from './Split'
import { compactWindowWidth } from './windowCompact'
import type { MacToolbarItem } from '@one/runtime/macos/toolbar-record'

function AppKitSplitHost(props: SplitHostProps) {
  const {
    collapsed,
    sidebar,
    focusedSidebar,
    content,
    detail,
    dismissTo,
    columnVisibility,
    setColumnVisibility,
    sidebarWidth,
  } = props
  const scope = useRouteScope()
  const { navigation } = useAppRuntime()
  const layout = scope?.chain[scope.depth]?.file
  useLayoutEffect(() => {
    if (!layout) return
    return navigation.registerImmediateLayout(layout)
  }, [layout, navigation])
  const tabs = useContext(MacTabsSplitContext)
  const sidebarCollapsed =
    columnVisibility === 'detailOnly' ||
    (content !== undefined && columnVisibility === 'doubleColumn')
  const occupySidebar = !collapsed && !sidebarCollapsed
  const setSidebarAvailable = tabs?.setSidebarAvailable
  useLayoutEffect(() => {
    setSidebarAvailable?.(occupySidebar)
    return () => setSidebarAvailable?.(false)
  }, [setSidebarAvailable, occupySidebar])

  const screens = collapsed ? props.screens : detail
  const focused = collapsed ? props.focused : detail.at(-1)
  const options = collapsed ? undefined : focusedSidebar?.options
  const actions = new Map<string, () => void>()
  const headerContext = {
    canGoBack: false,
    tintColor: options?.headerTintColor ?? '#007aff',
  }
  const right =
    headerItems(
      options?.unstable_headerRightItems?.(headerContext),
      'sidebar.right',
      actions,
    ) ?? []
  // the sidebar's right items hold its trailing edge, across from the window controls
  const gap: MacToolbarItem = { kind: 'flexibleSpace' }
  const items: MacToolbarItem[] = [
    ...(headerItems(
      options?.unstable_headerLeftItems?.(headerContext),
      'sidebar.left',
      actions,
    ) ?? []),
    ...(right.length ? [gap, ...right] : []),
  ]
  return (
    <MacSplitContainer
      sidebar={
        !collapsed &&
        focusedSidebar && (
          <AppKitNavigatorScreens screens={sidebar} focused={focusedSidebar} />
        )
      }
      sidebarHeaderNode={tabs?.sidebarHeaderNode}
      sidebarHeaderHeight={!collapsed && tabs?.hasSidebarHeader ? 32 : undefined}
      middle={collapsed ? undefined : content?.element}
      content={
        focused && (
          <AppKitStackHost
            screens={screens}
            focused={focused}
            dismissTo={dismissTo}
            rootInPlace={!collapsed}
          />
        )
      }
      sidebarWidth={sidebarWidth?.ideal ?? 320}
      minSidebarWidth={sidebarWidth?.min ?? 200}
      maxSidebarWidth={sidebarWidth?.max ?? 480}
      sidebarCollapsed={collapsed || sidebarCollapsed}
      middleCollapsed={columnVisibility === 'detailOnly'}
      toolbarItems={collapsed ? undefined : items}
      onEvent={({ event, payload }) => {
        if (event === 'toolbarAction' && typeof payload.id === 'string')
          actions.get(payload.id)?.()
        if (event === 'sidebarCollapsed' && typeof payload.collapsed === 'boolean')
          setColumnVisibility(
            payload.collapsed ? (content ? 'doubleColumn' : 'detailOnly') : 'all',
          )
      }}
    />
  )
}

export function AppKitSplit(props: SplitProps) {
  const layoutWidth = useMacWindowLayoutWidth()
  const frame = useOptionalSafeAreaFrame(layoutWidth === undefined)
  const width = layoutWidth ?? frame.width
  return (
    <LayoutSplit
      {...props}
      Host={AppKitSplitHost}
      collapsed={width < compactWindowWidth}
    />
  )
}
