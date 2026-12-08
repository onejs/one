// HTMLImageElement's image request state, read from the core's resource
// (plans/one/one-v3/html-api-series-a.md row 14)

import {
  EventType,
  ResourceState,
  type PeachResource,
  type PeachResourceEvent,
} from '../../web/coreContract'
import { ElementAttributes } from './dom-attributes'

const decodes = new WeakMap<
  ElementImage,
  { resolve(): void; reject(error: Error): void }[]
>()

export abstract class ElementImage extends ElementAttributes {
  abstract readonly resource: PeachResource

  private get request() {
    if (this.dom?.tag !== 'img' || !this.resource) return
    return this.container.core.resourceRead(this.resource)
  }

  get naturalWidth() {
    return this.dom?.tag === 'img' ? (this.request?.width ?? 0) : undefined
  }

  get naturalHeight() {
    return this.dom?.tag === 'img' ? (this.request?.height ?? 0) : undefined
  }

  // an image with no source, a loaded image and a broken one are complete
  get complete() {
    if (this.dom?.tag !== 'img') return undefined
    const state = this.request?.state
    return (
      state === undefined ||
      state === ResourceState.loaded ||
      state === ResourceState.failed
    )
  }

  get currentSrc() {
    if (this.dom?.tag !== 'img') return undefined
    return this.resource ? (this.getAttribute('src') ?? '') : ''
  }

  // a decoded image resolves in a later task, as the spec's parallel decode does
  decode() {
    const state = this.request?.state
    if (state === ResourceState.loaded)
      return new Promise<void>((resolve) => setTimeout(resolve, 0))
    if (state === undefined || state === ResourceState.failed)
      return Promise.reject(
        new DOMException('The source image cannot be decoded.', 'EncodingError'),
      )
    return new Promise<void>((resolve, reject) => {
      const waiting = decodes.get(this) ?? []
      waiting.push({ resolve, reject })
      decodes.set(this, waiting)
    })
  }
}

// the core settled this image's request: decodes waiting on it settle, then
// the element fires load or error
export function imageSettled(
  image: ElementImage,
  event: PeachResourceEvent,
  fire: (type: 'load' | 'error') => void,
) {
  if (event.resource !== image.resource) return
  const loaded = event.type === EventType.resourceLoaded
  for (const waiting of decodes.get(image) ?? [])
    if (loaded) waiting.resolve()
    else
      waiting.reject(
        new DOMException('The source image cannot be decoded.', 'EncodingError'),
      )
  decodes.delete(image)
  fire(loaded ? 'load' : 'error')
}
