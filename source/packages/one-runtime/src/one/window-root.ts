import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot, type PeachRoot } from '../web/react-client'
import { withNativeStylesheets } from './native-stylesheets'
import type { createDesktopCore } from '../core/ios/native-core'
import type { PeachDevice } from '../web/coreContract'
import type { ReactNode } from 'react'

export function mountWindowRoot(
  core: ReturnType<typeof createDesktopCore>,
  device: PeachDevice,
  id = 'main',
  activeElement?: () => PeachRoot['activeElement'],
) {
  if (id === 'main') installDOMGlobals(core, activeElement)
  const root = createRoot(core, core.createSurface(device))
  const detachCommands = globalThis.peachReadCommands && attachCommandFocus(id, root)
  return {
    root,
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
