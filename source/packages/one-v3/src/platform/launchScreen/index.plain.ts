import { readLaunchScreenConfig } from './config'
import { Cover } from './Cover.plain'
import type { LaunchScreen as LaunchScreenApi, LaunchScreenHideOptions } from './types'
import type {} from '@one/runtime/native/hostCallContract'
import type {} from '@one/runtime/native/launchSplashContract'

export const LaunchScreen: LaunchScreenApi = Object.freeze({
  preventAutoHide() {
    __peachCall('holdLaunchScreen')
  },
  hide(options?: LaunchScreenHideOptions) {
    __peachCall('hideLaunchScreen', options?.fade ? 1 : 0)
  },
  Cover,
  get artworkWidth() {
    return (
      globalThis.__peachLaunchSplash?.light.imageWidth ??
      readLaunchScreenConfig()?.width ??
      null
    )
  },
})
