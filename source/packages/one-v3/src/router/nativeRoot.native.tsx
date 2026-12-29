import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { reactNativeBarAppearance } from '@one/runtime/ios/react-native-bar-appearance'
import { SafeAreaProvider } from './safeAreaNative.native'
import { UIKitRoot } from './uikitRoot.ios'
import type { RootProps } from './routeContext'

export function Root(props: RootProps) {
  return (
    <SafeAreaProvider>
      <BarAppearanceContext value={reactNativeBarAppearance}>
        <UIKitRoot {...props} />
      </BarAppearanceContext>
    </SafeAreaProvider>
  )
}

export * from './nativeNavigation.native'
