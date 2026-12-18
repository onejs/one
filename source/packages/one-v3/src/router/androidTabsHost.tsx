import { AndroidTabsContainer, AndroidTabsScreen } from '@one/runtime/android/native-tabs'
import { NativeView } from '@one/runtime/native/view'
import {
  Activity,
  isValidElement,
  useState,
  type ComponentProps,
  type ContextType,
} from 'react'
import { HostInactiveBoundary } from './inactive'
import { tabIconValue } from './tabOptions'
import type { ScreenOptions } from './Stack'
import type { TabsHostContext } from './tabsHostContext'
import type { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'

interface AndroidTabAppearance {
  resolveColor(
    color: ScreenOptions['tabBarActiveTintColor'],
  ): ReturnType<React.ContextType<typeof BarAppearanceContext>['processColor']>
  resolveImage(source: unknown): { uri: string } | undefined
}

export function createAndroidTabsHost({
  resolveColor,
  resolveImage,
}: AndroidTabAppearance) {
  return function AndroidTabsHost({
    screens,
    focused,
    select,
    onTabPress,
    tabBar,
  }: ComponentProps<NonNullable<ContextType<typeof TabsHostContext>>>) {
    const [visited, setVisited] = useState(() => new Set<string>())
    if (!visited.has(focused.key)) setVisited(new Set(visited).add(focused.key))
    const hidden = focused.options.href === null
    const selected = hidden
      ? screens.find((screen) => screen.options.href !== null)
      : focused
    if (!selected) return focused.element
    const { tabBarStyle, tabBarHidden } = selected.options
    const barHidden = tabBarHidden ?? tabBarStyle?.display === 'none'
    return (
      <>
        <Activity mode={hidden ? 'hidden' : 'visible'}>
          <AndroidTabsContainer
            style={{ flex: 1 }}
            navStateRequest={{ selectedScreenKey: selected.key, baseProvenance: 0 }}
            tabBarHidden={tabBar !== undefined || barHidden}
            onTabSelected={({ nativeEvent }) => {
              const { selectedScreenKey } = nativeEvent
              if (
                nativeEvent.actionOrigin !== 'user' ||
                typeof selectedScreenKey !== 'string'
              )
                return
              if (onTabPress?.(selectedScreenKey)) return
              if (selectedScreenKey !== selected.key) select(selectedScreenKey)
            }}
            onTabSelectionPrevented={({ nativeEvent }) => {
              const { preventedScreenKey } = nativeEvent
              if (typeof preventedScreenKey === 'string') onTabPress?.(preventedScreenKey)
            }}
          >
            {screens
              .filter((screen) => screen.options.href !== null)
              .map(({ key, name, options, element }) => {
                const active = key === selected.key
                // material's bar icon size; an element icon draws into the item's drawable
                const [plainIcon, focusedIcon] = [false, true].map((focused) =>
                  tabIconValue(options.tabBarIcon, {
                    focused,
                    color:
                      (focused
                        ? options.tabBarActiveTintColor
                        : options.tabBarInactiveTintColor) ?? '#000000',
                    size: 24,
                  }),
                )
                const icon = active ? focusedIcon : plainIcon
                const resource =
                  icon &&
                  typeof icon === 'object' &&
                  'type' in icon &&
                  icon.type === 'drawable' &&
                  'name' in icon &&
                  typeof icon.name === 'string'
                    ? icon.name
                    : undefined
                const image =
                  icon &&
                  typeof icon === 'object' &&
                  'type' in icon &&
                  icon.type === 'image' &&
                  'source' in icon
                    ? resolveImage(icon.source)
                    : undefined
                return (
                  <AndroidTabsScreen
                    key={key}
                    screenKey={key}
                    title={
                      typeof options.tabBarLabel === 'string'
                        ? options.tabBarLabel
                        : (options.title ?? name)
                    }
                    drawableIconResourceName={resource}
                    imageIconResource={image}
                    icon={isValidElement(plainIcon) ? plainIcon : undefined}
                    selectedIcon={isValidElement(focusedIcon) ? focusedIcon : undefined}
                    preventNativeSelection={options.tabBarSelectionEnabled === false}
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
                        : undefined
                    }
                    standardAppearance={{
                      tabBarBackgroundColor: resolveColor(tabBarStyle?.backgroundColor),
                      tabBarItemLabelVisibilityMode:
                        options.tabBarItemLabelVisibilityMode,
                      normal: {
                        tabBarItemIconColor: resolveColor(
                          options.tabBarInactiveTintColor,
                        ),
                      },
                      selected: {
                        tabBarItemIconColor: resolveColor(options.tabBarActiveTintColor),
                      },
                    }}
                  >
                    {options.lazy !== true || visited.has(key) ? (
                      <HostInactiveBoundary
                        hidden={!active}
                        inactive={options.inactive ?? 'pause'}
                      >
                        {options.sceneStyle ? (
                          <NativeView style={[{ flex: 1 }, options.sceneStyle]}>
                            {element}
                          </NativeView>
                        ) : (
                          element
                        )}
                      </HostInactiveBoundary>
                    ) : null}
                  </AndroidTabsScreen>
                )
              })}
          </AndroidTabsContainer>
          {!barHidden && tabBar}
        </Activity>
        {hidden && focused.element}
      </>
    )
  }
}
