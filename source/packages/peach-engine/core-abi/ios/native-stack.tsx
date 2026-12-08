import { withReactNativeBarAppearance } from '@one/runtime/ios/react-native-bar-appearance'
import { UIKitStack, type StackChrome } from '@one/runtime/ios/uikit-stack'
/// <reference path="./native-stack-header.d.ts" />
import {
  getDefaultHeaderHeight,
  HeaderHeightContext,
  HeaderShownContext,
} from '@react-navigation/elements'
import { Color } from '@react-navigation/elements/internal'
import {
  NavigationContext,
  NavigationRouteContext,
  StackActions,
  useTheme,
} from '@react-navigation/native'
import { AnimatedHeaderHeightContext } from '@react-navigation/native-stack/animated-header-context'
import {
  useLayoutEffect,
  useMemo,
  useState,
  type ComponentProps,
  type ReactNode,
} from 'react'
import { Animated } from 'react-native'
import {
  resolveSheetAllowedDetents,
  resolveSheetInitialDetentIndex,
  resolveSheetLargestUndimmedDetent,
} from 'react-native-screens/src/components/helpers/sheet'
import type { TextInputChangeEvent } from '../../../one-v3/src/platform/universal/TextInput/textInputTypes'
import type { InactiveMode } from '../../../one-v3/src/router/inactive'
import type { MenuEntry } from '../../../one-v3/src/router/uikitStackTypes'
import type {
  NativeStackHeaderItem,
  NativeStackHeaderItemMenuAction,
  NativeStackHeaderItemMenuSubmenu,
  NativeStackHeaderItemProps,
  NativeStackNavigationOptions,
  NativeStackView as UpstreamStackView,
} from '@react-navigation/native-stack'

const ReactNativeUIKitStack = withReactNativeBarAppearance(UIKitStack)

// react-native-screens names what a covered screen does 'none', 'pause' or 'unmount'
const inactiveModes: Record<'none' | 'pause' | 'unmount', InactiveMode> = {
  none: 'keep',
  pause: 'pause',
  unmount: 'unmount',
}

function HeaderAnimation({ height, children }: { height: number; children: ReactNode }) {
  const [value] = useState(() => new Animated.Value(height))
  const [state] = useState(() =>
    value.interpolate({ inputRange: [0, 1], outputRange: [0, 1] }),
  )
  useLayoutEffect(() => value.setValue(height), [value, height])
  return (
    <AnimatedHeaderHeightContext value={state}>{children}</AnimatedHeaderHeightContext>
  )
}

const chrome: StackChrome = {
  height: HeaderHeightContext,
  shown: HeaderShownContext,
  animation: HeaderAnimation,
  initialHeight: getDefaultHeaderHeight,
  resolveSheet(options, contentHeight) {
    const detents = resolveSheetAllowedDetents(options.sheetAllowedDetents ?? [1])
    const last = detents.length - 1
    return {
      detents,
      contentHeight,
      undimmed: resolveSheetLargestUndimmedDetent(
        options.sheetLargestUndimmedDetentIndex ?? -1,
        last,
      ),
      initial: resolveSheetInitialDetentIndex(options.sheetInitialDetentIndex ?? 0, last),
      grabberVisible: options.sheetGrabberVisible ?? false,
      cornerRadius: options.sheetCornerRadius ?? -1,
      expandsWhenScrolledToEdge: options.sheetExpandsWhenScrolledToEdge ?? true,
    }
  },
}

type StackOptions = ComponentProps<typeof UIKitStack>['descriptors'][string]['options']
type StackHeaderItem = ReturnType<
  NonNullable<StackOptions['unstable_headerRightItems']>
>[number]

// react navigation names header callbacks and labels the react native way; the shared
// uikit stack takes one's web names
function menuEntry(
  entry: NativeStackHeaderItemMenuAction | NativeStackHeaderItemMenuSubmenu,
): MenuEntry {
  if (entry.type === 'submenu') return { ...entry, items: entry.items.map(menuEntry) }
  const { onPress, ...action } = entry
  return { ...action, onClick: onPress }
}

function headerItem(item: NativeStackHeaderItem): StackHeaderItem {
  if (item.type === 'spacing' || item.type === 'custom') return item
  const { accessibilityLabel, accessibilityHint, ...rest } = item
  const named = {
    ...rest,
    'aria-label': accessibilityLabel,
    'aria-description': accessibilityHint,
  }
  if (named.type === 'menu')
    return { ...named, menu: { ...named.menu, items: named.menu.items.map(menuEntry) } }
  const { onPress, ...button } = named
  return { ...button, onClick: onPress }
}

function headerItems(
  items: ((props: NativeStackHeaderItemProps) => NativeStackHeaderItem[]) | undefined,
) {
  return items && ((props: NativeStackHeaderItemProps) => items(props).map(headerItem))
}

function headerSearch(search: NativeStackNavigationOptions['headerSearchBarOptions']) {
  if (!search) return search
  const { onChange, ...rest } = search
  return {
    ...rest,
    onChange:
      onChange &&
      ((event: TextInputChangeEvent) =>
        // RNSSearchBar's events carry only the text, as React Native delivers them
        Reflect.apply(onChange, undefined, [
          { nativeEvent: { text: event.target.value } },
        ])),
  }
}

export function NativeStackView({
  state,
  descriptors,
  navigation,
}: ComponentProps<typeof UpstreamStackView>) {
  const { colors, fonts } = useTheme()
  const screens = useMemo(
    () =>
      Object.fromEntries(
        Object.entries(descriptors).map(([key, descriptor]) => {
          const { inactiveBehavior, headerSearchBarOptions, ...options } =
            descriptor.options
          return [
            key,
            {
              route: descriptor.route,
              options: {
                ...options,
                headerSearchBarOptions: headerSearch(headerSearchBarOptions),
                unstable_headerLeftItems: headerItems(options.unstable_headerLeftItems),
                unstable_headerRightItems: headerItems(options.unstable_headerRightItems),
                inactive: inactiveModes[inactiveBehavior ?? 'pause'],
              },
              render: descriptor.render,
              canGoBack: descriptor.navigation.canGoBack,
              wrapHeader: (children: React.ReactNode) => (
                <NavigationContext value={descriptor.navigation}>
                  <NavigationRouteContext value={descriptor.route}>
                    {children}
                  </NavigationRouteContext>
                </NavigationContext>
              ),
            },
          ]
        }),
      ),
    [descriptors],
  )
  return (
    <ReactNativeUIKitStack
      state={state}
      descriptors={screens}
      appearance={{ colors, fonts, foreground: Color.foreground }}
      chrome={chrome}
      dismiss={(count) =>
        navigation.dispatch({ ...StackActions.pop(count), target: state.key })
      }
      onTransition={(type, target, closing) =>
        navigation.emit({ type, target, data: { closing } })
      }
      onGestureCancel={(target) => navigation.emit({ type: 'gestureCancel', target })}
      onDetentChange={(target, index) =>
        navigation.emit({
          type: 'sheetDetentChange',
          target,
          data: { index, stable: true },
        })
      }
    />
  )
}
