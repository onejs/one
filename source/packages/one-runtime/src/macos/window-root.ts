import {
  createContext,
  createElement,
  useContext,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import { setFrameEventDispatch } from '../core/ios/frame-event-registration'
import { setStyleScheme, type DeviceMetrics } from '../native/style-viewport'
import { withNativeStylesheets } from '../one/native-stylesheets'
import { Personality, type PeachDevice } from '../web/coreContract'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot } from '../web/react-client'
import { createMacNativeCore } from './native-core'
import type { NativeSurfaceBridge } from '../core/ios/native-core'

type Mount = (identifier: string, route: string) => ReactNode | Promise<ReactNode>

const WindowLayoutWidth = createContext({
  subscribe: (_listener: () => void) => () => {},
  getSnapshot: (): number | undefined => undefined,
})

export function useMacWindowLayoutWidth() {
  const { subscribe, getSnapshot } = useContext(WindowLayoutWidth)
  return useSyncExternalStore(subscribe, getSnapshot)
}

declare global {
  var peachMountMacWindow: (
    identifier: string,
    route: string,
    metrics: DeviceMetrics,
    call: NativeSurfaceBridge['call'],
    commit: NativeSurfaceBridge['commit'],
  ) => {
    resize(
      width: number,
      height: number,
      scale: number,
      dark: boolean,
      safeTop: number,
      safeRight: number,
      safeBottom: number,
      safeLeft: number,
      cornerTopLeft: number,
      cornerTopRight: number,
      cornerBottomRight: number,
      cornerBottomLeft: number,
    ): void
    liveResize(active: boolean, width: number): void
    becameKey(): void
    close(): void
  }
}

export function installMacWindowRenderer(
  mount: Mount,
  attachFocus: (id: string, root: ReturnType<typeof createRoot>) => () => void,
) {
  let keyRoot: ReturnType<typeof createRoot> | undefined
  globalThis.peachMountMacWindow = (identifier, route, metrics, call, commit) => {
    const device: PeachDevice = {
      personality: Personality.none,
      ...metrics.window,
      dark: metrics.dark,
      safeTop: metrics.safeArea.top,
      safeRight: metrics.safeArea.right,
      safeBottom: metrics.safeArea.bottom,
      safeLeft: metrics.safeArea.left,
      cornerRadii: metrics.cornerRadii,
    }
    const changes = new Set<() => void>()
    const core = createMacNativeCore({
      call,
      commit,
      styleViewport: () => device,
      observeStyleViewport(change) {
        changes.add(change)
        return () => void changes.delete(change)
      },
    })
    core.requestFrame = () => call('requestFrame')
    const surface = core.createSurface(device)
    if (identifier === 'main')
      installDOMGlobals(core, () => keyRoot?.activeElement ?? null)
    const root = createRoot(core, surface, (callback) => {
      requestAnimationFrame(callback)
    })
    setFrameEventDispatch(root, call)
    const detachFocus = attachFocus(identifier, root)
    let resizing = false
    let layoutWidth = device.width
    const layoutListeners = new Set<() => void>()
    const windowLayoutWidth = {
      subscribe(listener: () => void) {
        layoutListeners.add(listener)
        return () => {
          layoutListeners.delete(listener)
        }
      },
      getSnapshot: () => layoutWidth,
    }
    function updateLayoutWidth(width: number) {
      if (resizing || layoutWidth === width) return
      layoutWidth = width
      for (const listener of layoutListeners) listener()
    }
    let closed = false
    void Promise.resolve()
      .then(() => mount(identifier, route))
      .then((app) => {
        if (!closed) {
          root.render(
            withNativeStylesheets(
              createElement(
                WindowLayoutWidth.Provider,
                { value: windowLayoutWidth },
                app,
              ),
            ),
          )
        }
      })
      .catch((error) => console.error('One window failed to mount', route, error))
    return {
      resize(
        width,
        height,
        scale,
        dark,
        safeTop,
        safeRight,
        safeBottom,
        safeLeft,
        cornerTopLeft,
        cornerTopRight,
        cornerBottomRight,
        cornerBottomLeft,
      ) {
        Object.assign(device, {
          width,
          height,
          scale,
          dark,
          safeTop,
          safeRight,
          safeBottom,
          safeLeft,
          cornerRadii: [
            cornerTopLeft,
            cornerTopRight,
            cornerBottomRight,
            cornerBottomLeft,
          ],
        })
        for (const change of changes) change()
        setStyleScheme(dark)
        updateLayoutWidth(width)
      },
      becameKey() {
        keyRoot = root
      },
      liveResize(active, width) {
        resizing = active
        updateLayoutWidth(width)
      },
      close() {
        closed = true
        if (keyRoot === root) keyRoot = undefined
        detachFocus()
        root.unmount()
        core.destroySurface(surface)
      },
    }
  }
}
