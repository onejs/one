import { useSyncExternalStore } from 'react'
import { Values, type Value } from './values.web'

export type WindowValues = Readonly<{
  width: Value<number>
  height: Value<number>
}>

const serverSize = { width: 0, height: 0 }
let size = serverSize

function readSize() {
  const viewport = window.visualViewport
  const width = viewport
    ? Math.round(viewport.width * viewport.scale)
    : document.documentElement.clientWidth
  const height = viewport
    ? Math.round(viewport.height * viewport.scale)
    : document.documentElement.clientHeight
  if (size.width !== width || size.height !== height) size = { width, height }
  return size
}

function subscribe(onResize: () => void) {
  const source = window.visualViewport ?? window
  source.addEventListener('resize', onResize)
  return () => source.removeEventListener('resize', onResize)
}

function subscribeNothing() {
  return () => {}
}

export function useWindowSize() {
  return useSyncExternalStore(subscribe, readSize, () => serverSize)
}

export function useWindowWidthAtLeast(breakpoint: number, enabled = true): boolean {
  return useSyncExternalStore(
    enabled ? subscribe : subscribeNothing,
    () => enabled && readSize().width >= breakpoint,
    () => false,
  )
}

const widthSource = Values.value(0)
const heightSource = Values.value(0)
const windowValues: WindowValues = Object.freeze({
  width: Values.derive(() => widthSource.get()),
  height: Values.derive(() => heightSource.get()),
})

let windowValueUsers = 0
let unwatchWindowValues: (() => void) | undefined

function syncWindowValues() {
  const next = readSize()
  if (widthSource.get() === next.width && heightSource.get() === next.height) return
  Values.batch(() => {
    widthSource.set(next.width)
    heightSource.set(next.height)
  })
}

// only a page that hydrates has the server's 0 to match
function currentWindowValues() {
  syncWindowValues()
  return windowValues
}

function observeWindowValues() {
  windowValueUsers++
  if (windowValueUsers === 1) {
    unwatchWindowValues = subscribe(syncWindowValues)
  }
  return () => {
    if (--windowValueUsers === 0) {
      unwatchWindowValues?.()
      unwatchWindowValues = undefined
    }
  }
}

export function useWindowValues(): WindowValues {
  return useSyncExternalStore(
    observeWindowValues,
    currentWindowValues,
    () => windowValues,
  )
}
