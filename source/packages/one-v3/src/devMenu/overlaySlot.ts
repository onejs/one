import type { ComponentType } from 'react'

export type DevMenuOverlayComponent = ComponentType<{ route: () => string }>

let registeredOverlay: DevMenuOverlayComponent | null = null

export function registerDevMenuOverlay(component: DevMenuOverlayComponent) {
  registeredOverlay = component
}

export function getDevMenuOverlay(): DevMenuOverlayComponent | null {
  return registeredOverlay
}
