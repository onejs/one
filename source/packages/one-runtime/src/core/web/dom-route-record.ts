import { wasmRuntime } from './wasm-runtime'
import type { PeachCore } from '../../web/coreContract'

// native/core/peach_core_dom_route.h: the event types the core routes, in its
// peach_dom_event order, and the steps of a route
export const DOM_ROUTE_TYPES = [
  'pointerdown',
  'pointermove',
  'pointerup',
  'pointercancel',
  'pointerover',
  'pointerout',
  'pointerenter',
  'pointerleave',
  'gotpointercapture',
  'lostpointercapture',
  'touchstart',
  'touchmove',
  'touchend',
  'touchcancel',
  'mousedown',
  'mouseup',
  'mousemove',
  'mouseover',
  'mouseout',
  'mouseenter',
  'mouseleave',
  'click',
  'dblclick',
  'contextmenu',
  'wheel',
] as const

// peach_css_motion_kind's order. they share the listen bit after the routed types,
// PEACH_DOM_MOTION: the core sends them only where one is heard
export const MOTION_TYPES = [
  'animationstart',
  'animationiteration',
  'animationend',
  'animationcancel',
  'transitionrun',
  'transitionstart',
  'transitionend',
  'transitioncancel',
] as const

export const DOM_ROUTE_INDEX: ReadonlyMap<string, number> = new Map<string, number>([
  ...DOM_ROUTE_TYPES.map((type, index) => [type, index] as const),
  ...MOTION_TYPES.map((type) => [type, DOM_ROUTE_TYPES.length] as const),
])

export const DomStep = {
  outerCapture: 0,
  reactCapture: 1,
  capture: 2,
  reactTarget: 3,
  targetCapture: 4,
  targetBubble: 5,
  bubble: 6,
  reactBubble: 7,
  outerBubble: 8,
  leave: 9,
  enter: 10,
} as const

export const DomRouteFlag = { bubbles: 1, react: 2, boundary: 4 } as const
export const DomListenFlag = { outer: 1, element: 2, disabled: 4 } as const

// peach_dom_listen: one mask per handler kind, a bit per DOM_ROUTE_TYPES entry
export type DomListen = {
  reactCapture: number
  reactBubble: number
  capture: number
  bubble: number
}

// peach_dom_route_step: a node handle, the step, and on a boundary step the
// enter and leave types no listener hears at the node
export const DOM_ROUTE_STEP_BYTES = 16

export function domListenRecord(listen: DomListen) {
  return new Uint8Array(
    Uint32Array.of(
      listen.reactCapture >>> 0,
      listen.reactBubble >>> 0,
      listen.capture >>> 0,
      listen.bubble >>> 0,
    ).buffer,
  )
}

export const sameDomListen = (a: DomListen, b: DomListen) =>
  a.reactCapture === b.reactCapture &&
  a.reactBubble === b.reactBubble &&
  a.capture === b.capture &&
  a.bubble === b.bubble

export function attachWasmDomRoute(host: PeachCore) {
  const { core, bytes, int, withTransfer, hasExport } = wasmRuntime(host)
  if (!hasExport('peach_dom_route')) return
  host.domRoute = (target, type, flags, out, related = 0) =>
    withTransfer(out.byteLength, (pointer) => {
      const count = int(
        'peach_dom_route',
        core,
        BigInt(target),
        type,
        flags,
        pointer,
        out.byteLength / DOM_ROUTE_STEP_BYTES,
        BigInt(related),
      )
      const written = Math.min(count * DOM_ROUTE_STEP_BYTES, out.byteLength)
      out.set(bytes().subarray(pointer, pointer + written))
      return count
    })
}
