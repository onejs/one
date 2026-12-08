import { createElement, Fragment, type ReactNode } from 'react'
import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { createNativeCore } from '../core/ios/native-core'
import { withNativeStylesheets } from '../one/native-stylesheets'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot } from '../web/react-client'

declare global {
  var peachDisposeWindowsRoot: (() => void) | undefined
  var peachWindowsStartupFailed: (error: unknown) => void
}

export function mountWindowsRoot() {
  const core = createNativeCore('windows')
  const root = createRoot(core, core.createSurface(globalThis.peachDevice))
  installDOMGlobals(core, () => root.activeElement)
  const detachCommands = globalThis.peachReadCommands && attachCommandFocus('main', root)
  globalThis.peachDisposeWindowsRoot = () => {
    root.unmount()
    detachCommands?.()
  }
  globalThis.peachTick = () => root.dispatch(core.drainEvents())
  return {
    render(app: ReactNode) {
      root.render(
        createElement(
          Fragment,
          null,
          createElement('style', null, ':where(body) { background-color: Canvas; }'),
          withNativeStylesheets(app),
        ),
      )
    },
  }
}
