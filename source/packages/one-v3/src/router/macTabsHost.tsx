import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { NativeMacButton, NativeMacSegmentedControl } from '@one/runtime/macos/controls'
import { MacSplitContainer } from '@one/runtime/macos/split-container'
import { NativeSystemImage } from '@one/runtime/macos/system-image'
import { writeMacToolbarChoice } from '@one/runtime/macos/toolbar-record'
import { NativeView } from '@one/runtime/native/view'
import {
  createContext,
  isValidElement,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react'
import { useSystemScheme } from '../platform/desktopServices'
import { VirtualList } from '../ui/VirtualList.native'
import { AppKitNavigatorScreens } from './macStackHost'
import { resolveTabIcon, tabBadge, tabIconValue } from './tabOptions'
import type { TabsHostProps } from './Tabs'
import type { PeachInstance } from '@one/runtime/web/react-client'

export const MacTabsSplitContext = createContext<
  | {
      hasSidebarHeader: boolean
      sidebarHeaderNode: number
      setSidebarAvailable(available: boolean): void
    }
  | undefined
>(undefined)

// one persistent overlay positioned over the active split's sidebar header so
// switching tabs never swaps or reparents NSSegmentedControl mid-animation.
// omit geometry fields so React re-renders never overwrite PeachMacSplit's edges.
const sharedSidebarHeaderPane = {
  position: 'absolute' as const,
  zIndex: 20,
}

function MacTabsSegmentedHeader({
  labels,
  systemImages,
  badgedIds,
  itemCount,
  selectedIndex,
  onSelectIndex,
}: {
  labels: string[]
  systemImages: string[]
  badgedIds: string[]
  itemCount: number
  selectedIndex: number
  onSelectIndex: (index: number) => boolean
}) {
  const [acknowledged, setAcknowledged] = useState(0)
  // a selection commits in a transition, so the control keeps the pick until the
  // focused tab moves; acknowledging the old index would snap the control back
  const [pick, setPick] = useState<{ index: number; from: number }>()
  if (pick && pick.from !== selectedIndex) setPick(undefined)
  const shownIndex = pick?.from === selectedIndex ? pick.index : selectedIndex
  const onSelectSegment = useCallback(
    ({ nativeEvent }: { nativeEvent: { selectedIndex: number; eventCount: number } }) => {
      setPick(
        onSelectIndex(nativeEvent.selectedIndex)
          ? { index: nativeEvent.selectedIndex, from: selectedIndex }
          : undefined,
      )
      setAcknowledged(nativeEvent.eventCount)
    },
    [onSelectIndex, selectedIndex],
  )
  return (
    <div
      style={{
        width: '100%',
        height: 32,
        paddingLeft: 10,
        paddingRight: 10,
        paddingTop: 2,
        paddingBottom: 2,
        boxSizing: 'border-box',
      }}
    >
      <div style={{ position: 'relative', width: '100%', height: 28 }}>
        <NativeMacSegmentedControl
          accessibilityLabel="Tabs"
          labels={labels}
          systemImages={systemImages}
          selectedIndex={shownIndex}
          acknowledgedEvent={acknowledged}
          revision={0}
          controlRole="tabs"
          borderShape="capsule"
          distribution="fillEqually"
          style={{ width: '100%', height: 28 }}
          onSelectedIndexChange={onSelectSegment}
        />
        {badgedIds.map(
          (id, index) =>
            id !== '' &&
            index !== shownIndex && (
              <div
                key={id}
                style={{
                  position: 'absolute',
                  top: 5,
                  left: `${((index + 0.7) / itemCount) * 100}%`,
                  width: 5,
                  height: 5,
                  borderRadius: 3,
                  backgroundColor: '#ff9f0a',
                  pointerEvents: 'none',
                }}
              />
            ),
        )}
      </div>
    </div>
  )
}

export function AppKitTabsHost({
  screens,
  visited,
  focused,
  select,
  onTabPress,
  tabBar,
}: TabsHostProps) {
  const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
  const iconViews = useRef(new Map<string, PeachInstance>())
  const screenViews = useRef(new Map<string, PeachInstance>())
  const [collapsed, setCollapsed] = useState(false)
  const [sidebarAvailable, setSidebarAvailable] = useState(false)
  const dark = useSystemScheme() === 'dark'
  const { options } = focused
  const sidebar =
    options.tabBarControllerMode === 'tabSidebar' &&
    options.tabBarSidebarPreferredPlacement !== 'tabBar'
  const barVisible = !options.tabBarHidden && options.tabBarStyle?.display !== 'none'
  const visible = barVisible && tabBar === undefined
  const items = screens.flatMap((screen) => {
    if (screen.options.href === null) return []
    const active = screen === focused
    const value = tabIconValue(screen.options.tabBarIcon, {
      focused: active,
      color: dark ? '#f1f1f2' : '#222',
      size: 16,
    })
    const icon = resolveTabIcon(value)
    return [
      {
        id: screen.name,
        label: screen.options.title ?? screen.name,
        image: icon?.type === 'sfSymbol' ? icon.name : undefined,
        element: isValidElement(value) ? value : undefined,
        badge: tabBadge(screen.options.tabBarBadge),
        selects: screen.options.tabBarSelectionEnabled !== false,
      },
    ]
  })
  const selectedIndex = items.findIndex(({ id }) => id === focused.name)
  const press = (id: string) => {
    const tab = items.find((item) => item.id === id)
    if (!tab || onTabPress?.(id) || !tab.selects) return false
    select(id)
    return true
  }
  const selectIndexRef = useRef<(index: number) => boolean>(null)
  useLayoutEffect(() => {
    selectIndexRef.current = (index: number) => {
      const tab = items[index]
      return tab !== undefined && press(tab.id)
    }
  })
  const onSelectIndex = useCallback(
    (index: number) => selectIndexRef.current?.(index) ?? false,
    [],
  )
  const showSidebar = visible && sidebar && items.length > 0
  const nested = focused.element.props.depth < focused.element.props.chain.length - 1
  const separateSidebar = showSidebar && !nested
  const showSidebarHeader = showSidebar && nested
  const itemCount = items.length
  const labelsKey = items.map(({ label }) => label).join('\0')
  const imagesKey = items.map(({ image }) => image ?? '').join('\0')
  const badgesKey = items
    .map(({ id, badge }) => (badge !== undefined ? id : ''))
    .join('\0')
  const labels = useMemo(() => (labelsKey ? labelsKey.split('\0') : []), [labelsKey])
  const systemImages = useMemo(
    () => (imagesKey ? imagesKey.split('\0') : []),
    [imagesKey],
  )
  const badgedIds = useMemo(() => (badgesKey ? badgesKey.split('\0') : []), [badgesKey])
  const hasSidebarHeader = showSidebarHeader && itemCount > 0
  const [sidebarHeaderNode, setSidebarHeaderNode] = useState(0)
  const setSidebarHeaderView = useCallback((view: PeachInstance | null) => {
    setSidebarHeaderNode(view?.node ?? 0)
  }, [])
  const split = useMemo(
    () => ({ hasSidebarHeader, sidebarHeaderNode, setSidebarAvailable }),
    [hasSidebarHeader, sidebarHeaderNode],
  )
  useLayoutEffect(() => {
    const hasTabs = visible && items.length > 0
    const showTabs = hasTabs && (!showSidebar || (nested ? !sidebarAvailable : collapsed))
    const record = new ContainerRecord(ContainerKind.macTabs)
      .flag(separateSidebar)
      .flag(collapsed)
      .flag(hasTabs)
    if (hasTabs) {
      record.number(selectedIndex).count(items.length)
      for (const item of items)
        writeMacToolbarChoice(record, {
          ...item,
          iconNode: iconViews.current.get(item.id)?.node,
        })
    }
    record.flag(hasTabs && !showTabs)
    const keptNodes: number[] = []
    for (const screen of visited) {
      const node = screenViews.current.get(screen.key)?.node
      if (node !== undefined) keptNodes.push(node)
    }
    const activeNode = screenViews.current.get(focused.key)?.node ?? 0
    record.number(activeNode).count(keptNodes.length)
    for (const node of keptNodes) record.number(node)
    controller.current!.send(record)
  })
  const content = (
    <MacTabsSplitContext value={split}>
      <AppKitNavigatorScreens
        screens={visited}
        focused={focused}
        screenViews={screenViews}
      />
    </MacTabsSplitContext>
  )
  const container = (
    <NativeContainer
      controller={controller}
      kind="macTabs"
      style={{ flex: 1 }}
      onEvent={({ event, payload }) => {
        if (event === 'tabPress' && typeof payload.id === 'string') press(payload.id)
      }}
    >
      {/* element icons the toolbar draws as template images */}
      <NativeView
        style={{ position: 'absolute', width: 0, height: 0, overflow: 'hidden' }}
      >
        {items.map(
          ({ id, element }) =>
            element && (
              <NativeView
                key={id}
                ref={(view) => {
                  if (view) iconViews.current.set(id, view)
                  else iconViews.current.delete(id)
                }}
                style={{ width: 16, height: 16 }}
              >
                {element}
              </NativeView>
            ),
        )}
      </NativeView>
      {separateSidebar ? (
        <MacSplitContainer
          sidebarWidth={200}
          minSidebarWidth={128}
          maxSidebarWidth={360}
          sidebarCollapsed={collapsed}
          onEvent={({ event, payload }) => {
            if (event === 'sidebarCollapsed') setCollapsed(payload.collapsed === true)
          }}
          content={content}
          sidebar={
            <VirtualList
              items={items}
              itemKey={(item) => item.id}
              estimatedRowHeight={30}
              selectedKey={focused.name}
              isItemSelectable={(item) => item.selects}
              onSelectItem={(item) => press(item.id)}
              renderItem={({ id, label, badge, image, element, selects }) =>
                selects ? (
                  <div
                    style={{
                      alignItems: 'center',
                      color: dark ? '#f1f1f2' : '#222',
                      fontFamily: 'system-ui',
                      fontSize: 13,
                      display: 'flex',
                      flex: 1,
                      flexDirection: 'row',
                      gap: 8,
                      paddingInline: 12,
                    }}
                  >
                    {element ??
                      (image && (
                        <NativeSystemImage
                          systemName={image}
                          size={16}
                          style={{ width: 16, height: 16 }}
                        />
                      ))}
                    <span style={{ flex: 1, color: dark ? '#f1f1f2' : '#222' }}>
                      {label}
                    </span>
                    {badge !== undefined && (
                      <span style={{ color: dark ? '#f1f1f2' : '#222' }}>{badge}</span>
                    )}
                  </div>
                ) : (
                  <NativeMacButton
                    title={label}
                    systemImage={image}
                    bordered={false}
                    accessibilityLabel={label}
                    onButtonPress={() => press(id)}
                    style={{ width: '100%', height: 28 }}
                  />
                )
              }
            />
          }
        />
      ) : (
        content
      )}
      {hasSidebarHeader && (
        <NativeView ref={setSidebarHeaderView} style={sharedSidebarHeaderPane}>
          <MacTabsSegmentedHeader
            labels={labels}
            systemImages={systemImages}
            badgedIds={badgedIds}
            itemCount={itemCount}
            selectedIndex={selectedIndex}
            onSelectIndex={onSelectIndex}
          />
        </NativeView>
      )}
    </NativeContainer>
  )
  return tabBar === undefined ? (
    container
  ) : (
    <NativeView style={{ flex: 1 }}>
      {container}
      {barVisible && tabBar}
    </NativeView>
  )
}
