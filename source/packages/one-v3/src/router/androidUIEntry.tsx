import './mobileAppearance.css'
import { AndroidStack } from '@one/runtime/android/native-stack'
import { nativeCssColor } from '@one/runtime/ios/native-color'
import { PictureInPictureHost } from '../platform/ui/PictureInPicture.plain.android'
import { startAndroidApp } from './androidEntry'
import { createAndroidTabsHost } from './androidTabsHost'
import { Root } from './routeContext'
import { SafeAreaRoot } from './safeAreaRoot.native'
import { StackHostContext } from './Stack'
import { TabsHostContext } from './tabsHostContext'

const AndroidTabsHost = createAndroidTabsHost({
  resolveColor(color) {
    const rgba = typeof color === 'string' ? nativeCssColor(color) : undefined
    return rgba === undefined ? undefined : (rgba << 24) | (rgba >>> 8)
  },
  resolveImage: (source) => (typeof source === 'string' ? { uri: source } : undefined),
})

export function createApp(options: Parameters<typeof startAndroidApp>[0]) {
  return startAndroidApp(
    options,
    Root,
    (app) => (
      <SafeAreaRoot>
        <StackHostContext value={AndroidStack}>
          <TabsHostContext value={AndroidTabsHost}>
            {app}
            <PictureInPictureHost />
          </TabsHostContext>
        </StackHostContext>
      </SafeAreaRoot>
    ),
    true,
  )
}
