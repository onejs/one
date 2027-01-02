import { withReactNativeBarAppearance } from '@one/runtime/ios/react-native-bar-appearance'
import { UIKitStack, type StackChrome } from '@one/runtime/ios/uikit-stack'
/// <reference path="./native-stack-header.d.ts" />
import { HeaderHeightContext, HeaderShownContext } from '@react-navigation/elements'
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
import { nativeStackOptions } from '../react-native/native-stack-options'
import {
  badgeForeground,
  coveredScreens,
  getDefaultHeaderHeight,
} from './native-stack-version'
import type { NativeStackView as UpstreamStackView } from '@react-navigation/native-stack'

const ReactNativeUIKitStack = withReactNativeBarAppearance(UIKitStack)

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

export function NativeStackView({
  state,
  descriptors,
  navigation,
}: ComponentProps<typeof UpstreamStackView>) {
  const { colors, fonts, dark } = useTheme()
  const screens = useMemo(
    () =>
      Object.fromEntries(
        Object.entries(descriptors).map(([key, descriptor]) => [
          key,
          {
            route: descriptor.route,
            options: nativeStackOptions({
              inactiveBehavior: coveredScreens,
              ...descriptor.options,
            }),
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
        ]),
      ),
    [descriptors],
  )
  return (
    <ReactNativeUIKitStack
      state={state}
      descriptors={screens}
      appearance={{
        colors,
        fonts,
        foreground: badgeForeground,
        userInterfaceStyle: dark ? 'dark' : 'light',
      }}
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
