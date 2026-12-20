/// <reference path="./web/assets.d.ts" />

import { RecognizerFlag } from './gesture/codes'
import { createGestureModule } from './gesture/gestureArena'
import {
  createSlot,
  Gestures as gestureMethods,
  flatten,
  attachGesturePlan,
  useGesturePlan,
  type Gesture,
  type GesturePlan,
} from './gesturePlan'
import wasmUrl from './web/gestures.wasm?url'
import type { BrowserGestures } from './gesture/browserGestures'

export type * from './gesturePlan'

function loadGestures() {
  const core = fetch(wasmUrl)
    .then((response) => {
      if (!response.ok)
        throw new Error(`Could not load One gesture core: ${response.status}`)
      return response.arrayBuffer()
    })
    .then((bytes) => createGestureModule(bytes))
  return Promise.all([core, import('./gesture/browserGestures')])
}

let module: ReturnType<typeof loadGestures> | undefined
const arenas = new WeakMap<Document, BrowserGestures>()

function mount(target: unknown, plan: GesturePlan, current: () => Gesture[]) {
  if (!(target instanceof HTMLElement || target instanceof SVGElement))
    throw new Error('useGesture requires a mounted One element')
  const gestures = flatten(plan)
  if (
    gestures.every(
      ({ declaration }) => (declaration.descriptor.flags ?? 0) & RecognizerFlag.disabled,
    )
  )
    return () => {}
  const slots = gestures.map(createSlot)
  const document = target.ownerDocument
  module ??= loadGestures()
  let cancelled = false
  let release: (() => void) | undefined
  void module.then(([wasm, { BrowserGestures }]) => {
    if (cancelled) return
    let arena = arenas.get(document)
    if (!arena) {
      arena = new BrowserGestures(document, wasm)
      arenas.set(document, arena)
    }
    const unmount = arena.mount(target, plan, current, slots)
    arena.users++
    release = () => {
      unmount()
      if (--arena.users === 0) {
        arena.destroy()
        arenas.delete(document)
      }
    }
  })
  return () => {
    cancelled = true
    release?.()
  }
}

type WebGestures = Readonly<typeof gestureMethods>
export const Gestures: WebGestures = Object.freeze({ ...gestureMethods })

export function useGesture(plan?: GesturePlan) {
  return useGesturePlan(plan, mount)
}

// attaches a plan to an element without React; update and dispose follow the element's lifetime
export function attachGesture(element: Element, plan: GesturePlan) {
  return attachGesturePlan(mount, element, plan)
}
