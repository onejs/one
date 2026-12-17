/// <reference path="../../platform/web/assets.d.ts" />

import { observeBounds, observedBounds } from '../../platform/observedBounds'
import { sceneHooks } from './input'
import animation from './world-animation.wasm?url'
import effects from './world-effects.wasm?url'
import environment from './world-environment.wasm?url'
import lighting from './world-lighting.wasm?url'
import particles from './world-particles.wasm?url'
import wasmUrl from './world.wasm?url'
import { createWorldHost } from './worldHost'
import type { World } from '../world'
import type { Resources } from './nativeScene'

type Host = ReturnType<typeof createWorldHost>
const featureUrls = [animation, effects, particles, environment, lighting] as const

let loading: Promise<Host> | undefined

export function prepareBrowserWorld() {
  return (loading ??= WebAssembly.compileStreaming(fetch(wasmUrl))
    .then((module) =>
      createWorldHost(module, (feature) =>
        WebAssembly.compileStreaming(fetch(featureUrls[feature])),
      ),
    )
    .catch((error: unknown) => {
      loading = undefined
      throw error
    }))
}

export function startBrowserScene(
  host: Host,
  canvas: HTMLCanvasElement,
  context: GPUCanvasContext,
  world: World,
  shader: string,
  schema: Uint32Array,
  resources: Resources,
  frameDue: (time: number) => boolean,
) {
  // webkit can drop entire batches of indexed indirect draws. compact them in wasm.
  const { userAgent } = navigator
  const directDraws =
    /\bAppleWebKit\//.test(userAgent) &&
    !/\b(?:Chrome|HeadlessChrome|Chromium)\//.test(userAgent)
  const browserResources = directDraws ? { ...resources, directDraws } : resources
  return host.renderer(
    { canvas, context },
    world.attachNativeWorld(host.create),
    shader,
    schema,
    browserResources,
    (owner) => {
      const listeners = new AbortController()
      const releaseBounds = observeBounds(canvas)
      let active = true
      let frame: number | undefined
      let pending = 0
      const completed = () => {
        pending--
      }
      function wake() {
        if (active && frame === undefined) frame = requestAnimationFrame(draw)
      }
      const pollGamepads = sceneHooks.browser?.(world, wake, listeners.signal)
      function draw(time: number) {
        frame = undefined
        // keep at most one frame queued behind the one executing on the GPU.
        if (!frameDue(time) || pending >= 2) {
          wake()
          return
        }
        const pads = pollGamepads?.()
        if (host.event(owner, 1, time) || pads) {
          pending++
          void resources.device.queue.onSubmittedWorkDone().then(completed, completed)
          wake()
        }
      }
      const phases = [
        'pointerdown',
        'pointermove',
        'pointerup',
        'pointercancel',
        'lostpointercapture',
      ] as const
      phases.forEach((type, phase) => {
        canvas.addEventListener(
          type,
          (event) => {
            if (phase === 0 && event.isTrusted) canvas.setPointerCapture(event.pointerId)
            const rect = observedBounds(canvas)
            if (!rect) return
            const kind =
              event.pointerType === 'touch' ? 1 : event.pointerType === 'pen' ? 2 : 0
            host.browserPointer(
              owner,
              Math.min(phase, 3),
              event.pointerId,
              event.clientX - rect.left,
              event.clientY - rect.top,
              rect.width,
              rect.height,
              event.timeStamp,
              kind,
              event.button,
              event.buttons,
            )
            wake()
          },
          { signal: listeners.signal },
        )
      })
      return {
        get active() {
          return active
        },
        wake,
        close() {
          if (!active) return
          active = false
          if (frame !== undefined) cancelAnimationFrame(frame)
          releaseBounds?.()
          listeners.abort()
          host.event(owner, 3)
          context.unconfigure()
        },
      }
    },
  )
}
