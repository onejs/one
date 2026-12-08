import { styleSchemaFingerprint } from '@one/runtime/core/style/schema'
import {
  HoverPhase,
  Personality,
  PointerPhase,
  type PeachCore,
  type PeachHtmlGeometry,
} from '@one/runtime/web/coreContract'
import {
  createGestureApp,
  GESTURE_APP_HEIGHT,
  GESTURE_APP_WIDTH,
  type GestureApp,
} from './gesture-app'
import {
  createImageApp,
  IMAGE_APP_HEIGHT,
  IMAGE_APP_WIDTH,
  type ImageApp,
} from './image-app'
import {
  createListApp,
  IMAGE_URL,
  LIST_HEIGHT,
  LIST_WIDTH,
  type ListApp,
} from './list-app'
import type { createWasmCore } from '../../../one-runtime/src/web/standalone-wasm-link'
import type { LightWebProbe } from './lightWebContract'

// one page that runs the list app unchanged on tier 1 (`?tier=1`, the DOM
// core), tier 2 (`?tier=2`, the Skia-free core's light wasm on WebGPU) or the
// full engine (`?tier=3`, the closure core's abi wasm), with the same font.
// `?manual` leaves ticking to the probe. `?app=image&personality=<n>` runs the
// image app instead under that personality, `?app=gesture` the gesture app,
// `?app=react` the list app written as React components (react-list-app.ts).
const params = new URL(location.href).searchParams
const tier = params.get('tier') === '3' ? 3 : params.get('tier') === '2' ? 2 : 1
const imageApp = params.get('app') === 'image'
const gestureApp = params.get('app') === 'gesture'
const reactApp = params.get('app') === 'react'
const width = imageApp ? IMAGE_APP_WIDTH : gestureApp ? GESTURE_APP_WIDTH : LIST_WIDTH
const height = imageApp ? IMAGE_APP_HEIGHT : gestureApp ? GESTURE_APP_HEIGHT : LIST_HEIGHT
const host = document.getElementById('app')
if (!host) throw new Error('missing #app')
const font = new Uint8Array(await (await fetch('font.ttf')).arrayBuffer())

const scale = 2
const canvas = () => {
  const element = document.createElement('canvas')
  element.width = width * scale
  element.height = height * scale
  element.style.width = `${width}px`
  element.style.height = `${height}px`
  element.style.touchAction = 'none'
  host.append(element)
  const phases = {
    pointerdown: PointerPhase.down,
    pointermove: PointerPhase.move,
    pointerup: PointerPhase.up,
    pointercancel: PointerPhase.cancel,
  } as const
  const down = new Set<number>()
  // a mouse or pen moving with nothing pressed, or leaving, is the hover stream
  const hovering = (event: PointerEvent) =>
    (event.pointerType === 'mouse' || event.pointerType === 'pen') &&
    !down.has(event.pointerId)
  const at = (event: MouseEvent) => {
    const bounds = element.getBoundingClientRect()
    return [event.clientX - bounds.left, event.clientY - bounds.top] as const
  }
  for (const [type, phase] of Object.entries(phases))
    element.addEventListener(type, (event) => {
      if (!(event instanceof PointerEvent)) return
      if (phase === PointerPhase.down) {
        element.setPointerCapture(event.pointerId)
        down.add(event.pointerId)
      } else if (phase === PointerPhase.up || phase === PointerPhase.cancel)
        down.delete(event.pointerId)
      const [x, y] = at(event)
      if (phase === PointerPhase.move && hovering(event))
        core.hover(app.surface, HoverPhase.move, event.pointerId, x, y, event.timeStamp)
      else core.pointer(app.surface, phase, event.pointerId, x, y, event.timeStamp)
    })
  element.addEventListener(
    'wheel',
    (event) => {
      const [x, y] = at(event)
      const unit =
        event.deltaMode === WheelEvent.DOM_DELTA_LINE
          ? 16
          : event.deltaMode === WheelEvent.DOM_DELTA_PAGE
            ? height
            : 1
      if (
        wheel?.(
          app.surface,
          x,
          y,
          event.deltaX * unit,
          event.deltaY * unit,
          event.timeStamp,
        )
      )
        event.preventDefault()
    },
    { passive: false },
  )
  element.addEventListener('pointerleave', (event) => {
    if (hovering(event))
      core.hover(
        app.surface,
        HoverPhase.exit,
        event.pointerId,
        ...at(event),
        event.timeStamp,
      )
  })
  return element
}
const wasm = async (name: string) => (await fetch(name)).arrayBuffer()

let core: PeachCore
let domCore: (PeachCore & PeachHtmlGeometry) | undefined
let wheel: Awaited<ReturnType<typeof createWasmCore>>['wheel'] | undefined
let present = () => {}
if (tier === 1) {
  const [{ createDomCore }, gestures] = await Promise.all([
    import('./dom-core'),
    wasm('gestures.wasm'),
  ])
  let motion
  if (!imageApp && !gestureApp && !reactApp) {
    const [{ validKernel }, { runKernel }] = await Promise.all([
      import('@one/runtime/kernel/kernel'),
      import('@one/runtime/kernel/run-kernel'),
    ])
    motion = { validKernel, runKernel }
  }
  domCore = await createDomCore(host, gestures, motion)
  core = domCore
} else if (tier === 2) {
  const { createLightCore } = await import('./light-core')
  const light = await createLightCore({
    wasm: await wasm('light.wasm'),
    canvas: canvas(),
    scale,
  })
  core = light
  wheel = light.wheel
  present = () => light.present(app.surface)
} else {
  const [{ createWasmCore }, { closurePainter }, coreWasm] = await Promise.all([
    import('../../../one-runtime/src/web/standalone-wasm-link'),
    import('@one/runtime/web/wasm-core'),
    wasm('core.wasm'),
  ])
  const target = canvas()
  const closure = await createWasmCore(coreWasm, closurePainter)
  core = closure
  wheel = closure.wheel
  const context = target.getContext('2d')
  if (!context) throw new Error('2d canvas unavailable')
  present = () => closure.present(app.surface, context)
}
if (core.styleSchema() !== (await styleSchemaFingerprint()))
  throw new Error('core reads another style schema')
await core.font(font)
let list: ListApp | undefined
let images: ImageApp | undefined
let gestures: GestureApp | undefined
const personalities = [Personality.none, Personality.ios, Personality.android] as const
const app = imageApp
  ? (images = createImageApp(
      core,
      IMAGE_URL,
      personalities[Number(params.get('personality'))] ?? Personality.none,
    ))
  : gestureApp
    ? (gestures = createGestureApp(core))
    : (list = reactApp
        ? (await import('./react-list-app')).createReactListApp(
            domCore ??
              (await import('@one/runtime/web/wasm-html').then((html) =>
                html.attachWasmFocus(html.attachWasmHtml(core)),
              )),
          )
        : createListApp(core))

function tick(timeMs: number) {
  app.tick(timeMs)
  present()
}
let manual = params.has('manual')
const loop = (timeMs: number) => {
  if (!manual) tick(timeMs)
  requestAnimationFrame(loop)
}
tick(performance.now())
requestAnimationFrame(loop)

const probe: LightWebProbe = {
  tier,
  size: { width, height },
  tick() {
    manual = true
    tick(performance.now())
    return list?.state() ?? gestures?.state() ?? []
  },
  gestureState(index, state, pointers) {
    manual = true
    if (!gestures) throw new Error('only the gesture app sets gesture state')
    gestures.setState(index, state, pointers)
    tick(performance.now())
    return gestures.state()
  },
  images() {
    manual = true
    tick(performance.now())
    return list?.images() ?? []
  },
  at(timeMs) {
    manual = true
    tick(timeMs)
    return images?.loads() ?? 0
  },
  spring(offsetMs) {
    manual = true
    if (!list) throw new Error('only the list app springs')
    tick(list.springAnchor() + offsetMs)
  },
}
globalThis.lightWeb = probe
