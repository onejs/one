import { AndroidStack } from '@one/runtime/android/native-stack'
import { StackActions, useIsFocused, useTheme } from '@react-navigation/native'
import { View } from 'react-native'
import { nativeStackOptions } from './native-stack-options'
import type { NativeStackView as UpstreamStackView } from '@react-navigation/native-stack'
import type { ComponentProps } from 'react'

export function NativeStackView({
  state,
  descriptors,
  navigation,
}: ComponentProps<typeof UpstreamStackView>) {
  const active = useIsFocused()
  const { colors } = useTheme()
  const screens = state.routes
    .slice(0, state.index + 1)
    .map<ComponentProps<typeof AndroidStack>['screens'][number]>(
      ({ key, name }, index) => {
        const { options, render } = descriptors[key]!
        const screenOptions = nativeStackOptions(options)
        if (screenOptions.headerShown === undefined) screenOptions.headerShown = true
        return {
          key,
          name,
          isFocused: active && index === state.index,
          options: screenOptions,
          element: (
            <View
              style={[
                { flex: 1, backgroundColor: colors.background },
                options.contentStyle,
              ]}
            >
              {render()}
            </View>
          ),
        }
      },
    )
  return (
    <AndroidStack
      screens={screens}
      focused={screens[state.index]!}
      dismissTo={(key) => {
        const index = screens.findIndex((screen) => screen.key === key)
        if (index >= 0 && index < state.index)
          navigation.dispatch({
            ...StackActions.pop(state.index - index),
            target: state.key,
          })
      }}
    />
  )
}
