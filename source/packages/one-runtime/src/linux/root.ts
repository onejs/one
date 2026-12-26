import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { createNativeCore, type NativeSurfaceBridge } from '../core/ios/native-core'
import { withNativeStylesheets } from '../one/native-stylesheets'
import { installDOMVirtualKeyboard } from '../web/dom-virtual-keyboard'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot } from '../web/react-client'
import type { PeachDevice, PeachNode } from '../web/coreContract'
import type { ReactNode } from 'react'

installDOMVirtualKeyboard({
  overlay: () => [0, 0, 0, 0],
  show() {},
  hide() {},
})

type LinuxWindow = {
  focus(active: boolean): void
  close(): void
}

declare global {
  var peachLinuxStartupFailed: (error: unknown) => void
  var peachDisposeLinuxRoot: (() => void) | undefined
  var peachLinuxAttachRoot: (id: string, dispatch: (() => void) | undefined) => void
  var peachLinuxGPUCanvas: (
    node: PeachNode,
    canvas: HTMLCanvasElement,
  ) => GPUCanvasContext | null
  var peachLinuxResetGPUCanvas: (context: GPUCanvasContext) => void
  var peachMountLinuxWindow: (
    id: string,
    route: string,
    device: PeachDevice,
    bridge: NativeSurfaceBridge,
  ) => LinuxWindow
}

let activeRoot: ReturnType<typeof createRoot> | undefined

function mountLinuxRoot(id: string, device: PeachDevice, bridge?: NativeSurfaceBridge) {
  const core = createNativeCore('linux', false, bridge)
  core.gpuCanvas = (node, canvas) =>
    canvas instanceof HTMLCanvasElement
      ? globalThis.peachLinuxGPUCanvas(node, canvas)
      : null
  core.resetGPUCanvas = globalThis.peachLinuxResetGPUCanvas
  core.releaseGPUCanvas = (context) => context.unconfigure()
  if (id === 'main') installDOMGlobals(core, () => activeRoot?.activeElement ?? null)
  const surface = core.createSurface(device)
  const root = createRoot(core, surface)
  const detachCommands = globalThis.peachReadCommands && attachCommandFocus(id, root)
  globalThis.peachLinuxAttachRoot(id, () => root.dispatch(core.drainEvents()))
  return {
    render(app: ReactNode) {
      root.render(withNativeStylesheets(app))
    },
    close() {
      globalThis.peachLinuxAttachRoot(id, undefined)
      if (activeRoot === root) activeRoot = undefined
      root.unmount()
      detachCommands?.()
    },
    focus(active: boolean) {
      if (active) activeRoot = root
    },
  }
}

export function startLinuxRoot(app: ReactNode) {
  const root = mountLinuxRoot('main', globalThis.peachDevice)
  globalThis.peachDisposeLinuxRoot = root.close
  root.focus(true)
  root.render(app)
}

export function installLinuxWindowRenderer(
  render: (id: string, route: string) => Promise<ReactNode>,
) {
  globalThis.peachMountLinuxWindow = (id, route, device, bridge) => {
    const root = mountLinuxRoot(id, device, bridge)
    let closed = false
    void render(id, route).then((app) => {
      if (!closed) root.render(app)
    }, globalThis.peachLinuxStartupFailed)
    return {
      focus: root.focus,
      close() {
        closed = true
        root.close()
      },
    }
  }
}
