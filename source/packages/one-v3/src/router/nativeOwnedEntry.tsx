import { createNativeRouteBridge } from '@one/runtime/ios/native-route-bridge'
import { startAppleRoot } from '@one/runtime/one/start-apple-root'
import { NativePortal } from '@one/runtime/react-native/native-portal'
import { getURL } from './nativeContext'
import { nativeLoaderURL } from './nativeLoader'
import {
  NativeRouteSurfaces,
  type NativeRouteModule,
  type NativeRouteRequest,
} from './nativeRouteHost'
import type { NativeViews } from '@one/runtime/react-native/native-views'

function loaderURL(href: string) {
  const url = new URL(href, getURL())
  return nativeLoaderURL(url.pathname, url.search)
}

export function createNativeOwnedApp(
  platform: 'ios' | 'macos',
  modules: Record<string, () => Promise<NativeRouteModule>>,
  Views?: typeof NativeViews,
) {
  const bridge = createNativeRouteBridge<NativeRouteRequest>()
  startAppleRoot(platform, async ({ NativeView }) => {
    const surfaces = (
      <NativeRouteSurfaces
        bridge={bridge}
        modules={modules}
        loaderURL={loaderURL}
        portal={NativePortal}
      />
    )
    return Views ? <Views NativeView={NativeView}>{surfaces}</Views> : surfaces
  })
}
