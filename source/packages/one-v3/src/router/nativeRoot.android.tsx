import { AndroidStack } from '@one/runtime/android/native-stack'
import { Image, processColor } from 'react-native'
import { createAndroidTabsHost } from './androidTabsHost'
import { Root as RouterRoot, type RootProps } from './routeContext'
import { SafeAreaProvider } from './safeAreaNative.native'
import { StackHostContext } from './Stack'
import { TabsHostContext } from './tabsHostContext'

const AndroidTabsHost = createAndroidTabsHost({
  resolveColor: processColor,
  resolveImage: (source) =>
    typeof source === 'number'
      ? (Image.resolveAssetSource(source) ?? undefined)
      : undefined,
})

export function Root(props: RootProps) {
  return (
    <SafeAreaProvider>
      <StackHostContext value={AndroidStack}>
        <TabsHostContext value={AndroidTabsHost}>
          <RouterRoot {...props} />
        </TabsHostContext>
      </StackHostContext>
    </SafeAreaProvider>
  )
}

export * from './nativeNavigation.native'
