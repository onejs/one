import './appleUIAppearance.css'
import { onAppleAppDeactivation } from '@one/runtime/one/apple-lifecycle.ios'
import { DevMenuRoot } from '../devMenu/DevMenuRoot.ios'
import { useSystemScheme } from '../platform/color/scheme.plain.ios'
import { createAppleApp, type AppleRootProps } from './appleEntry.native'
import { Root } from './routeContext'
import { SafeAreaRoot } from './safeAreaRoot.native'
import { UIKitRoot } from './uikitRoot.ios'

function AppRoot({
  NativeView: _nativeView,
  headless,
  wrapper: Wrapper,
  ...props
}: AppleRootProps) {
  const scheme = useSystemScheme()
  const app = headless ? <Root {...props} /> : <UIKitRoot {...props} scheme={scheme} />
  const route = () => props.runtime?.navigation.entry().location.href ?? ''
  return (
    <SafeAreaRoot>
      <DevMenuRoot route={route}>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</DevMenuRoot>
    </SafeAreaRoot>
  )
}

export function createApp(options: Parameters<typeof createAppleApp>[0]) {
  createAppleApp(options, AppRoot, onAppleAppDeactivation)
}
