import type {
  KeyboardEvent as Event,
  KeyboardEventName as EventName,
  KeyboardEventListener as Listener,
} from '../../../one-v3/src/platform/keyboardEventTypes'
import type {} from '../native/device-events'
const listeners = new Map<EventName, Set<Listener>>()

declare global {
  var peachKeyboardEvent: typeof dispatchKeyboardEvent | undefined
}

export function dispatchKeyboardEvent(name: EventName, event: Event) {
  const subscriptions = listeners.get(name)
  if (subscriptions) for (const receive of [...subscriptions]) receive(event)
}

export function onKeyboardEvent(name: EventName, receive: Listener) {
  const observer = globalThis.nativeModuleProxy.KeyboardObserver
  if (
    !observer ||
    typeof observer !== 'object' ||
    !('addListener' in observer) ||
    typeof observer.addListener !== 'function' ||
    !('removeListeners' in observer) ||
    typeof observer.removeListeners !== 'function'
  ) {
    throw new Error('native keyboard events are unavailable')
  }
  observer.addListener(name)
  globalThis.peachKeyboardEvent = dispatchKeyboardEvent
  const removeListeners = observer.removeListeners.bind(observer)
  return listenKeyboardEvent(name, receive, () => {
    removeListeners(1)
    if (listeners.size === 0 && globalThis.peachKeyboardEvent === dispatchKeyboardEvent)
      globalThis.peachKeyboardEvent = undefined
  })
}

export function listenKeyboardEvent(
  name: EventName,
  receive: Listener,
  onRemove?: () => void,
) {
  const subscriptions = listeners.get(name) ?? new Set<Listener>()
  const listener: Listener = (event) => receive(event)
  subscriptions.add(listener)
  listeners.set(name, subscriptions)
  return () => {
    if (!subscriptions.delete(listener)) return
    if (subscriptions.size === 0) listeners.delete(name)
    onRemove?.()
  }
}
