import { unavailableOnMac } from '../nativeError'
import type { LaunchScreen as LaunchScreenApi } from './types'

declare global {
  function __peachDesktop(op: 'holdLaunchScreen' | 'hideLaunchScreen'): void
}

export const LaunchScreen: LaunchScreenApi = Object.freeze({
  preventAutoHide() {
    __peachDesktop('holdLaunchScreen')
  },
  hide() {
    __peachDesktop('hideLaunchScreen')
  },
  Cover() {
    throw unavailableOnMac('LaunchScreen.Cover')
  },
  artworkWidth: null,
})
