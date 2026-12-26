import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot, type PeachRoot } from '../web/react-client'
import { withNativeStylesheets } from './native-stylesheets'
import type { NativeCore } from '../core/ios/native-core'
import type { PeachDevice } from '../web/coreContract'
import type { ReactNode } from 'react'

export function mountWindowRoot(
  core: NativeCore,
  device: PeachDevice,
  id = 'main',
  activeElement?: () => PeachRoot['activeElement'],
) {
  if (id === 'main') installDOMGlobals(core, activeElement)
  const surface = core.createSurface(device)
  const root = createRoot(core, surface)
  const detachCommands = globalThis.peachReadCommands && attachCommandFocus(id, root)
  return {
    root,
    surface,
    dispatch: () => root.dispatch(core.drainEvents()),
    render(app: ReactNode) {
      root.render(withNativeStylesheets(app))
    },
    close() {
      root.unmount()
      detachCommands?.()
    },
  }
}
