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
import { tabIconValue, type TabsScreenOptions } from './tabOptions'
import type { TabsHostContext } from './tabsHostContext'
import type { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'

interface AndroidTabAppearance {
  resolveColor(
    color: TabsScreenOptions['tabBarActiveTintColor'],
  ): ReturnType<React.ContextType<typeof BarAppearanceContext>['processColor']>
  // an image import, which react native numbers
  resolveImage?(source: unknown): { uri: string } | undefined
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
                const picture =
                  icon &&
                  typeof icon === 'object' &&
                  'type' in icon &&
                  icon.type === 'image' &&
                  'source' in icon
                    ? icon
                    : undefined
                const source = Array.isArray(picture?.source)
                  ? picture.source[0]
                  : picture?.source
                const uri =
                  typeof source === 'object' && 'uri' in source ? source.uri : source
                const tinting =
                  picture && 'tinted' in picture && picture.tinted === false
                    ? 'original'
                    : undefined
                return (
                  <AndroidTabsScreen
                    key={key}
                    screenKey={key}
                    title={options.tabBarLabel ?? options.title ?? name}
                    drawableIconResourceName={resource}
                    imageIconResource={
                      typeof uri === 'string' ? { uri } : resolveImage?.(source)
                    }
                    iconTinting={tinting}
                    selectedIconTinting={tinting}
                    icon={isValidElement(plainIcon) ? plainIcon : undefined}
                    selectedIcon={isValidElement(focusedIcon) ? focusedIcon : undefined}
                    preventNativeSelection={options.tabBarSelectionEnabled === false}
                    badgeValue={
                      options.tabBarBadge === undefined
                        ? undefined
                        : String(options.tabBarBadge)
                    }
                    tabBarItemTestID={options.tabBarButtonTestID}
                    tabBarItemAccessibilityLabel={options.tabBarAccessibilityLabel}
                    standardAppearance={{
                      tabBarBackgroundColor: resolveColor(tabBarStyle?.backgroundColor),
                      tabBarItemLabelVisibilityMode:
                        options.tabBarItemLabelVisibilityMode,
                      tabBarItemActiveIndicatorColor: resolveColor(
                        options.tabBarActiveIndicatorColor,
                      ),
                      tabBarItemTitleFontFamily: options.tabBarLabelStyle?.fontFamily,
                      tabBarItemTitleSmallLabelFontSize:
                        options.tabBarLabelStyle?.fontSize,
                      tabBarItemTitleLargeLabelFontSize:
                        options.tabBarLabelStyle?.fontSize,
                      tabBarItemTitleFontWeight:
                        options.tabBarLabelStyle?.fontWeight?.toString(),
                      tabBarItemTitleFontStyle: options.tabBarLabelStyle?.fontStyle,
                      normal: {
                        tabBarItemTitleFontColor: resolveColor(
                          options.tabBarInactiveTintColor ??
                            options.tabBarLabelStyle?.color,
                        ),
                        tabBarItemIconColor: resolveColor(
                          options.tabBarInactiveTintColor,
                        ),
                      },
                      selected: {
                        tabBarItemTitleFontColor: resolveColor(
                          options.tabBarActiveTintColor ??
                            options.tabBarLabelStyle?.color,
                        ),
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
