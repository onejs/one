import { createDesktopCore, type NativeSurfaceBridge } from '../core/ios/native-core'
import { mountWindowRoot } from '../one/window-root'
import { installDOMVirtualKeyboard } from '../web/dom-virtual-keyboard'
import type { PeachDevice, PeachNode } from '../web/coreContract'
import type { PeachRoot } from '../web/react-client'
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

let activeRoot: PeachRoot | undefined

function mountLinuxWindow(id: string, device: PeachDevice, bridge?: NativeSurfaceBridge) {
  const core = createDesktopCore('linux', bridge)
  core.gpuCanvas = (node, canvas) =>
    canvas instanceof HTMLCanvasElement
      ? globalThis.peachLinuxGPUCanvas(node, canvas)
      : null
  core.resetGPUCanvas = globalThis.peachLinuxResetGPUCanvas
  core.releaseGPUCanvas = (context) => context.unconfigure()
  const window = mountWindowRoot(
    core,
    device,
    id,
    () => activeRoot?.activeElement ?? null,
  )
  globalThis.peachLinuxAttachRoot(id, window.dispatch)
  return {
    render: window.render,
    close() {
      globalThis.peachLinuxAttachRoot(id, undefined)
      if (activeRoot === window.root) activeRoot = undefined
      window.close()
    },
    focus(active: boolean) {
      if (active) activeRoot = window.root
    },
  }
}

export function mountLinuxRoot() {
  const root = mountLinuxWindow('main', globalThis.peachDevice)
  globalThis.peachDisposeLinuxRoot = root.close
  root.focus(true)
  return root
}

export function installLinuxWindowRenderer(
  render: (id: string, route: string) => Promise<ReactNode>,
) {
  globalThis.peachMountLinuxWindow = (id, route, device, bridge) => {
    const root = mountLinuxWindow(id, device, bridge)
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
