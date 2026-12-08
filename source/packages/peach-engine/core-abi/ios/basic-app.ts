import { createRoot } from '@one/runtime/web/react-client'
import { createElement as h, type ComponentType } from 'react'
import { BasicScreen } from './basic-screen'
import type { ToggleProps } from '@one/runtime/ios/native-toggle'
import type {
  PeachCore,
  PeachDevice,
  PeachHtmlGeometry,
} from '@one/runtime/web/coreContract'

export function createBasicApp(
  core: PeachCore & PeachHtmlGeometry,
  device: PeachDevice,
  Toggle: ComponentType<ToggleProps>,
  GPU: ComponentType,
) {
  const surface = core.createSurface(device)
  const root = createRoot(core, surface)
  root.render(h(BasicScreen, { device, Toggle, GPU }))
  return root
}
