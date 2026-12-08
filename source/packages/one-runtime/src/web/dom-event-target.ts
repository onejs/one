// EventTarget for targets outside the element tree, such as the native window
// and document. elements carry the same three methods (PeachInstance).

import {
  addListener,
  dispatchOuter,
  outerListenersChanged,
  removeEventListenerFrom,
  type Event,
} from './dom-events'

type Callback = Parameters<typeof addListener>[2]

export class EventTarget {
  addEventListener(
    type: string,
    callback: Callback,
    options?: Parameters<typeof addListener>[3],
  ) {
    addListener(this, type, callback, options, outerListenersChanged)
  }
  removeEventListener(
    type: string,
    callback: Callback,
    options?: Parameters<typeof removeEventListenerFrom>[3],
  ) {
    removeEventListenerFrom(this, type, callback, options)
  }
  dispatchEvent(event: Event) {
    if (event.eventPhase !== 0)
      throw new Error('InvalidStateError: event is being dispatched')
    event.isTrusted = false
    return dispatchOuter(event, this)
  }
}
