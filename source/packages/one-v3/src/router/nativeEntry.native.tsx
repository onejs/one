import { onAppleAppDeactivation } from '@one/runtime/one/apple-app-services'
import { NativeViews } from '@one/runtime/react-native/native-views'
import { createAppleApp, type AppleRootProps } from './appleEntry.native'
import { Root } from './nativeRoot.native'

function CompatibilityRoot({ NativeView, wrapper: Wrapper, ...props }: AppleRootProps) {
  const app = <Root {...props} />
  return (
    <NativeViews NativeView={NativeView}>
      {Wrapper ? <Wrapper>{app}</Wrapper> : app}
    </NativeViews>
  )
}

export function createApp(options: Parameters<typeof createAppleApp>[0]) {
  createAppleApp(options, CompatibilityRoot, onAppleAppDeactivation)
}
