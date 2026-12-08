import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { reactNativeBarAppearance } from '@one/runtime/ios/react-native-bar-appearance'
import { useSystemScheme } from '../platform/color/scheme.plain.ios'
import { SafeAreaProvider } from './safeAreaNative.native'
import { UIKitRoot } from './uikitRoot.ios'
import type { RootProps } from './routeContext'

export function Root(props: RootProps) {
  const scheme = useSystemScheme()
  return (
    <SafeAreaProvider>
      <BarAppearanceContext value={reactNativeBarAppearance}>
        <UIKitRoot {...props} scheme={scheme} />
      </BarAppearanceContext>
    </SafeAreaProvider>
  )
}

export * from './nativeNavigation.native'
