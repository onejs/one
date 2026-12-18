import { isValidElement } from 'react'
import * as Tabs from '../ui/Tabs'
import { HostInactiveBoundary } from './inactive'
import { resolveTabIcon, tabBadge, tabIconValue } from './tabOptions'
import { withBasePath } from './webBasePath'
import { useCompactWebWindow } from './windowCompact'
import type { TabsHostProps } from './Tabs'

function DefaultWebTabs({
  screens,
  visited,
  focused,
  select,
  targets,
  onTabPress,
  tabBar,
}: TabsHostProps) {
  const compact = useCompactWebWindow()
  const sidebar =
    !compact &&
    focused.options.tabBarSidebarPreferredPlacement !== 'tabBar' &&
    (focused.options.tabBarControllerMode === 'tabSidebar' ||
      focused.options.tabBarSidebarPreferredPlacement === 'sidebar')
  const visible =
    focused.options.tabBarHidden !== true &&
    focused.options.tabBarStyle?.display !== 'none'
  const tabs = screens.filter(({ options }) => options.href !== null)
  return (
    <Tabs.Root
      value={focused.name}
      onValueChange={(name) => {
        const tab = tabs.find((screen) => screen.name === name)
        if (!tab || onTabPress?.(name) || tab.options.tabBarSelectionEnabled === false)
          return
        // the selection commits in the press, as a native tab bar switches at touch up
        select(name, true)
      }}
      orientation={sidebar ? 'vertical' : 'horizontal'}
      style={{
        display: 'flex',
        flex: 1,
        flexDirection: sidebar ? 'row' : 'column-reverse',
        width: '100%',
        minHeight: 0,
        minWidth: 0,
      }}
    >
      {visible && tabBar !== undefined && (
        <div style={{ flexShrink: 0, position: 'sticky', insetBlockEnd: 0 }}>
          {tabBar}
        </div>
      )}
      {visible && tabBar === undefined && (
        <Tabs.List
          style={{
            display: 'flex',
            flexDirection: sidebar ? 'column' : 'row',
            flexShrink: 0,
            position: sidebar ? undefined : 'sticky',
            insetBlockEnd: sidebar ? undefined : 0,
            overflow: 'auto',
            justifyContent: sidebar ? undefined : 'safe center',
            width: sidebar ? 'min(220px, 30%)' : undefined,
            padding: sidebar ? 8 : '4px 8px max(4px, env(safe-area-inset-bottom))',
            gap: 4,
            borderInlineEnd: sidebar
              ? '1px solid color-mix(in srgb, CanvasText 18%, transparent)'
              : undefined,
            borderBlockStart: sidebar
              ? undefined
              : '1px solid color-mix(in srgb, CanvasText 18%, transparent)',
            background: 'Canvas',
            color: 'CanvasText',
          }}
        >
          {tabs.map(({ name, options }) => {
            const selected = focused.name === name
            const tint = selected
              ? options.tabBarActiveTintColor
              : options.tabBarInactiveTintColor
            const iconValue = tabIconValue(options.tabBarIcon, {
              focused: selected,
              color: tint ?? 'currentColor',
              size: 18,
            })
            const icon = resolveTabIcon(iconValue)
            const src =
              icon?.type === 'image'
                ? typeof icon.source === 'string'
                  ? icon.source
                  : typeof icon.source === 'object' && 'uri' in icon.source
                    ? icon.source.uri
                    : undefined
                : undefined
            const badge = tabBadge(options.tabBarBadge)
            const href = targets.get(name)
            return (
              <Tabs.Tab
                key={name}
                value={name}
                // its route prepares as a link to it would, so a first press commits in the click
                data-one-prefetch={href === undefined ? undefined : withBasePath(href)}
                onClick={() => {
                  if (selected) onTabPress?.(name)
                }}
                style={{
                  border: 0,
                  borderRadius: 8,
                  background: selected
                    ? 'color-mix(in srgb, currentColor 10%, transparent)'
                    : 'transparent',
                  color: typeof tint === 'string' ? tint : 'inherit',
                  minHeight: 40,
                  minWidth: 44,
                  font: 'inherit',
                  fontSize: 13,
                  cursor: 'pointer',
                  display: 'flex',
                  alignItems: 'center',
                  justifyContent: sidebar ? 'start' : 'center',
                  gap: 6,
                  padding: '4px 10px',
                  whiteSpace: 'nowrap',
                }}
              >
                {isValidElement(iconValue)
                  ? iconValue
                  : src && (
                      <img alt="" draggable={false} src={src} width={18} height={18} />
                    )}
                <span>{options.title ?? name}</span>
                {badge !== undefined && badge !== '' && (
                  <span
                    style={{ minWidth: '1.25em', fontVariantNumeric: 'tabular-nums' }}
                  >
                    {badge}
                  </span>
                )}
              </Tabs.Tab>
            )
          })}
        </Tabs.List>
      )}
      {visited.map((screen) => (
        <Tabs.Panel
          key={screen.key}
          value={screen.name}
          keepMounted
          style={
            screen === focused
              ? {
                  display: 'flex',
                  flex: 1,
                  flexDirection: 'column',
                  minWidth: 0,
                  minHeight: 0,
                }
              : undefined
          }
        >
          <HostInactiveBoundary
            hidden={screen !== focused}
            inactive={screen.options.inactive}
          >
            {screen.element}
          </HostInactiveBoundary>
        </Tabs.Panel>
      ))}
    </Tabs.Root>
  )
}

export const WebTabsHost = /* @__PURE__ */ Object.assign(DefaultWebTabs, {
  web: true,
} as const)
