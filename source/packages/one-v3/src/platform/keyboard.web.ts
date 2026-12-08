import { useEffect } from 'react'
import { Values } from './values.web'
import type {
  KeyboardEvent,
  KeyboardEventName as EventName,
  KeyboardEventListener as Listener,
} from './keyboardEventTypes'

const height = Values.value(0)
const progress = Values.value(0)
const values = Object.freeze({
  height: Values.derive(() => height.get()),
  progress: Values.derive(() => progress.get()),
  visible: Values.derive(() => Number(height.get() > 0)),
})
const listeners = new Map<EventName, Set<Listener>>()
let users = 0
let lastFocused: WeakRef<HTMLElement> | undefined

function editable(element: Element | null): HTMLElement | null {
  if (element instanceof HTMLTextAreaElement)
    return element.readOnly || element.disabled || element.inputMode === 'none'
      ? null
      : element
  if (element instanceof HTMLInputElement)
    return !element.readOnly &&
      !element.disabled &&
      element.inputMode !== 'none' &&
      ['text', 'search', 'email', 'password', 'tel', 'url', 'number'].includes(
        element.type,
      )
      ? element
      : null
  return element instanceof HTMLElement && element.isContentEditable ? element : null
}

function focused() {
  let field = document.activeElement
  while (field?.shadowRoot?.activeElement) field = field.shadowRoot.activeElement
  return editable(field)
}

function publish(name: EventName, event: KeyboardEvent) {
  for (const listener of [...(listeners.get(name) ?? [])]) listener(event)
}

function watch() {
  if (window.visualViewport) return watchViewport(window.visualViewport)
}

function watchViewport(viewport: VisualViewport) {
  let width = document.documentElement.clientWidth
  let openHeight = 0
  let frame = coordinates(0)
  function coordinates(height: number) {
    return {
      screenX: window.screenX + viewport.offsetLeft,
      screenY: window.screenY + viewport.offsetTop + viewport.height,
      width: viewport.width,
      height,
    }
  }
  function measure() {
    const layout = document.documentElement
    const before = height.get()
    const resized = width !== layout.clientWidth
    width = layout.clientWidth
    const field = focused()
    if (field && lastFocused?.deref() !== field) lastFocused = new WeakRef(field)
    // the width ratio puts layout and visual viewport heights in the same units.
    const occluded = (layout.clientHeight * viewport.width) / width - viewport.height
    const next = !resized && (field || before > 0) && occluded > 0.5 ? occluded : 0
    const endCoordinates = coordinates(next)
    const startCoordinates = frame
    frame = endCoordinates
    if (
      next === before &&
      (!next ||
        (endCoordinates.screenX === startCoordinates.screenX &&
          endCoordinates.screenY === startCoordinates.screenY &&
          endCoordinates.width === startCoordinates.width))
    )
      return
    const event: KeyboardEvent = {
      startCoordinates,
      endCoordinates,
      duration: 0,
      easing: 'keyboard',
      isEventFromThisApp: true,
    }
    if (!before) publish('keyboardWillShow', event)
    if (!next) publish('keyboardWillHide', event)
    publish('keyboardWillChangeFrame', event)
    openHeight = next ? Math.max(openHeight, next) : 0
    Values.batch(() => {
      height.set(next)
      progress.set(next ? next / openHeight : 0)
    })
    publish('keyboardDidChangeFrame', event)
    if (!before) publish('keyboardDidShow', event)
    if (!next) publish('keyboardDidHide', event)
  }
  viewport.addEventListener('resize', measure)
  viewport.addEventListener('scroll', measure)
  window.addEventListener('resize', measure)
  document.addEventListener('focusin', measure)
  measure()
  return () => {
    viewport.removeEventListener('resize', measure)
    viewport.removeEventListener('scroll', measure)
    window.removeEventListener('resize', measure)
    document.removeEventListener('focusin', measure)
    openHeight = 0
    Values.batch(() => {
      height.set(0)
      progress.set(0)
    })
  }
}

let unwatch: (() => void) | undefined
function observe() {
  if (typeof window === 'undefined') return
  users++
  if (users === 1) unwatch = watch()
  return () => {
    if (--users === 0) {
      unwatch?.()
      unwatch = undefined
    }
  }
}

export function useKeyboardValues() {
  useEffect(observe, [])
  return values
}

function dismiss() {
  if (typeof document === 'undefined') return
  const field = focused()
  if (!field) return
  lastFocused = new WeakRef(field)
  field.blur()
}

function refocus() {
  const field = lastFocused?.deref()
  if (field?.isConnected) field.focus()
}

function onEvent(name: EventName, receive: Listener) {
  const group = listeners.get(name) ?? new Set<Listener>()
  const listener: Listener = (event) => receive(event)
  group.add(listener)
  listeners.set(name, group)
  const release = observe()
  return () => {
    if (!group.delete(listener)) return
    if (!group.size) listeners.delete(name)
    release?.()
  }
}

export const Keyboard = Object.freeze({
  dismiss,
  refocus,
  onEvent,
})
