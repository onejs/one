import { lazy } from 'react'
import { configureDevMenu as configureDevMenuBase } from './config'
import { registerDevMenuOverlay } from './overlaySlot'
import type { DevMenuOptions } from './types'

if (process.env.PEACH_DEV_MENU !== '0') {
  registerDevMenuOverlay(
    lazy(() =>
      import('./DevMenuOverlay.ios').then(({ DevMenuOverlay }) => ({
        default: DevMenuOverlay,
      })),
    ),
  )
}

export function configureDevMenu(next: DevMenuOptions) {
  configureDevMenuBase(next)
}
