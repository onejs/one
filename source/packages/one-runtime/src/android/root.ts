import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { createNativeCore } from '../core/ios/native-core'
import { withNativeStylesheets } from '../one/native-stylesheets'
import { Personality } from '../web/coreContract'
import { dispatchUncaught, dispatchUnhandledRejection } from '../web/dom-events'
import { installDOMVirtualKeyboard } from '../web/dom-virtual-keyboard'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot } from '../web/react-client'
import { addAndroidBackHandler } from './navigation'
import type { ReactNode } from 'react'

declare global {
  var peachAndroidDispatchEvents: (() => void) | undefined
  var peachDisposeDevRoot: (() => void) | undefined
}

export { androidSceneReady } from './navigation'

installDOMVirtualKeyboard({
  overlay: (overlays) => __peachCall('virtualKeyboardOverlaysContent', Number(overlays)),
  show: () => __peachCall('keyboardFocus'),
  hide: () => __peachCall('keyboardDismiss'),
})

// idle work runs after the next frame with what remains of that frame's budget, as a
// browser schedules it; a timeout runs it sooner with didTimeout set
const IDLE_FRAME_MS = 1000 / 60
const idleCallbacks = new Map<number, ReturnType<typeof setTimeout> | undefined>()
let nextIdle = 0
function finishIdle(id: number) {
  const timeout = idleCallbacks.get(id)
  if (!idleCallbacks.delete(id)) return false
  if (timeout !== undefined) clearTimeout(timeout)
  return true
}
globalThis.requestIdleCallback = (callback, options) => {
  const id = ++nextIdle
  const run = (didTimeout: boolean, deadline: number) => {
    if (finishIdle(id))
      callback({
        didTimeout,
        timeRemaining: () => Math.max(0, deadline - performance.now()),
      })
  }
  const timeout = options?.timeout
  idleCallbacks.set(
    id,
    timeout && timeout > 0 ? setTimeout(() => run(true, 0), timeout) : undefined,
  )
  requestAnimationFrame(() => {
    const deadline = performance.now() + IDLE_FRAME_MS
    setTimeout(() => run(false, deadline), 0)
  })
  return id
}
globalThis.cancelIdleCallback = (id) => {
  if (id != null) finishIdle(id)
}
const consoleText = (values: unknown[]) =>
  values
    .map((value) => {
      const title = String(value)
      if (!(value instanceof Error) || !value.stack) return title
      return value.stack.startsWith(title) ? value.stack : title + '\n' + value.stack
    })
    .join(' ')
// logcat's debug, info and warn priorities
for (const [method, priority] of [
  ['debug', 3],
  ['log', 4],
  ['info', 4],
  ['warn', 5],
] as const)
  console[method] = (...values: unknown[]) =>
    __peachCall('log', consoleText(values), priority)
console.error = (...values: unknown[]) => __peachCall('error', consoleText(values))
// bun prints what a timer, microtask or promise leaves uncaught to stderr, which logcat never
// reads, so it reaches the window's listeners and then logcat
process.on('uncaughtException', (error) => {
  if (!dispatchUncaught(error)) console.error(error)
})
process.on('unhandledRejection', (reason, promise) => {
  if (!dispatchUnhandledRejection(promise, reason)) console.error(reason)
})

export function startAndroidRoot(app: ReactNode, plain = false) {
  const core = Object.assign(createNativeCore('android', plain), {
    registerPresentationBack: addAndroidBackHandler,
  })
  installDOMGlobals(core)
  const surface = core.createSurface({
    ...globalThis.peachDevice,
    personality: Personality.android,
  })
  const root = createRoot(core, surface)
  const detachCommands = globalThis.peachReadCommands && attachCommandFocus('main', root)
  if (Reflect.get(globalThis, '__DEV__') === true) {
    globalThis.peachDisposeDevRoot = () => {
      root.unmount()
      detachCommands?.()
      globalThis.peachTick = () => {}
      globalThis.peachAndroidDispatchEvents = undefined
      core.destroySurface(surface)
    }
  }
  const dispatchEvents = () => root.dispatch(core.drainEvents())
  globalThis.peachTick = dispatchEvents
  globalThis.peachAndroidDispatchEvents = dispatchEvents
  root.render(withNativeStylesheets(app))
}
