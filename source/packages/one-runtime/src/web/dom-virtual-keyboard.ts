// navigator.virtualKeyboard (w3c virtualkeyboard): while overlaysContent is set the keyboard
// overlays the page, and boundingRect and env(keyboard-inset-*) follow its frame

import { EventTarget } from './dom-event-target'
import { dispatchOuter, Event } from './dom-events'
import { DOMRect } from './dom-rect'

type Frame = readonly number[]
type Host = {
  // sets the host's overlay mode and returns the keyboard frame as x, y, width, height
  overlay(overlays: boolean): Frame
  show(): void
  hide(): void
}
type Handler = (event: Event) => void

declare global {
  var peachVirtualKeyboardGeometry:
    | ((x: number, y: number, width: number, height: number) => void)
    | undefined
}

class VirtualKeyboard extends EventTarget {
  #host: Host
  #overlays = false
  #rect = new DOMRect(0, 0, 0, 0)
  #handler: Handler | null = null
  #invoke = (event: Event) => this.#handler?.call(this, event)

  constructor(host: Host) {
    super()
    this.#host = host
    globalThis.peachVirtualKeyboardGeometry = (x, y, width, height) =>
      this.#geometryChanged(x, y, width, height)
  }

  get overlaysContent() {
    return this.#overlays
  }
  set overlaysContent(value: boolean) {
    const overlays = Boolean(value)
    if (overlays === this.#overlays) return
    this.#overlays = overlays
    const [x = 0, y = 0, width = 0, height = 0] = this.#host.overlay(overlays)
    this.#rect = overlays ? new DOMRect(x, y, width, height) : new DOMRect(0, 0, 0, 0)
  }

  get boundingRect() {
    return this.#rect
  }

  show() {
    this.#host.show()
  }
  hide() {
    this.#host.hide()
  }

  get ongeometrychange() {
    return this.#handler
  }
  set ongeometrychange(handler: Handler | null) {
    if (typeof handler !== 'function') {
      this.removeEventListener('geometrychange', this.#invoke)
      this.#handler = null
      return
    }
    if (!this.#handler) this.addEventListener('geometrychange', this.#invoke)
    this.#handler = handler
  }

  #geometryChanged(x: number, y: number, width: number, height: number) {
    const rect = this.#rect
    if (!this.#overlays) return
    if (rect.x === x && rect.y === y && rect.width === width && rect.height === height)
      return
    this.#rect = new DOMRect(x, y, width, height)
    const event = new Event('geometrychange')
    event.isTrusted = true
    dispatchOuter(event, this)
  }
}

export function installDOMVirtualKeyboard(host: Host) {
  // a reload evaluates over the previous run, whose host may still overlay the keyboard
  host.overlay(false)
  Object.defineProperty(globalThis.navigator, 'virtualKeyboard', {
    value: new VirtualKeyboard(host),
    configurable: true,
  })
}

export function installDesktopVirtualKeyboard() {
  if (
    typeof globalThis.navigator === 'object' &&
    globalThis.navigator !== null &&
    !('virtualKeyboard' in globalThis.navigator)
  )
    installDOMVirtualKeyboard({
      overlay: () => [0, 0, 0, 0],
      show() {},
      hide() {},
    })
}
