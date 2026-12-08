import { mountStage, type MountedStage } from './mountStage'

class OneStageElement extends HTMLElement {
  static observedAttributes = ['src', 'width', 'height', 'fit', 'aria-label']

  #box = document.createElement('div')
  #style = document.createElement('style')
  #mounted: MountedStage | undefined
  #queued = false

  constructor() {
    super()
    Object.assign(this.#box.style, {
      display: 'grid',
      placeItems: 'center',
      overflow: 'hidden',
      width: '100%',
      height: '100%',
    })
    this.attachShadow({ mode: 'open' }).append(this.#style, this.#box)
  }

  connectedCallback() {
    this.#update()
  }

  disconnectedCallback() {
    this.#mounted?.dispose()
    this.#mounted = undefined
  }

  attributeChangedCallback(name: string, previous: string | null, next: string | null) {
    if (previous === next || !this.isConnected) return
    if (name === 'aria-label') {
      this.#mounted?.setLabel(next ?? undefined)
    } else if (!this.#queued) {
      this.#queued = true
      queueMicrotask(() => {
        this.#queued = false
        if (this.isConnected) this.#update()
      })
    }
  }

  post(data: unknown, transfer?: Transferable[]) {
    this.#mounted?.post(data, transfer)
  }

  #update() {
    this.disconnectedCallback()
    const source = this.getAttribute('src')
    const width = Number(this.getAttribute('width'))
    const height = Number(this.getAttribute('height'))
    const fit = this.getAttribute('fit') ?? 'contain'
    if (
      !source ||
      !Number.isFinite(width) ||
      width <= 0 ||
      !Number.isFinite(height) ||
      height <= 0
    )
      return
    if (fit !== 'contain' && fit !== 'pixel' && fit !== 'fill') {
      this.#report('Stage fit must be contain, pixel or fill')
      return
    }
    const worker = URL.parse(source, this.baseURI)
    if (!worker) {
      this.#report('Invalid Stage worker URL')
      return
    }
    this.#style.textContent = `:host { display: inline-block; vertical-align: top; width: ${width}px; height: ${height}px } :host([hidden]) { display: none }`
    this.#mounted = mountStage(this.#box, {
      worker,
      width,
      height,
      fit,
      onError: (message) => this.#report(message),
    })
    this.#mounted?.setLabel(this.getAttribute('aria-label') ?? undefined)
  }

  #report(message: string) {
    if (
      this.dispatchEvent(
        new CustomEvent('stageerror', { detail: message, cancelable: true }),
      )
    )
      console.error(message)
  }
}

if (!customElements.get('one-stage')) customElements.define('one-stage', OneStageElement)
