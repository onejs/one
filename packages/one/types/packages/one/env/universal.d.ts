/// <reference path="../env.d.ts" />
/// <reference path="./web-globals.d.ts" />

import type { CSSProperties as OneCSS } from "../src/jsx.js"
import type { DOMGlobal } from "../src/capabilities/manifest.generated.js"
import type { DOM } from "../src/dom/portableDom.js"

type ElementInterface<Instance> = {
  readonly prototype: Instance
  [Symbol.hasInstance](value: unknown): value is Instance
}

declare global {
  namespace WebAssembly {
    interface Module {}
  }

  interface OneStyleEnvironment {
    portable: true
  }

  namespace One {
    type CSSProperties = OneCSS
    type Element = DOM.Element
    type Event<Target extends Element = Element> = DOM.Event<Target>
  }

  interface Console {
    debug(...data: unknown[]): void
    error(...data: unknown[]): void
    info(...data: unknown[]): void
    log(...data: unknown[]): void
    warn(...data: unknown[]): void
  }
  var console: Console

  interface Event {
    readonly type: string
    readonly target: EventTarget | null
    readonly currentTarget: EventTarget | null
    readonly bubbles: boolean
    readonly cancelable: boolean
    readonly composed: boolean
    readonly defaultPrevented: boolean
    readonly eventPhase: number
    readonly timeStamp: number
    readonly isTrusted: boolean
    preventDefault(): void
    stopPropagation(): void
    stopImmediatePropagation(): void
    composedPath(): EventTarget[]
  }

  interface EventTarget {
    addEventListener(type: string, listener: DOM.EventListener | null, options?: boolean | DOM.EventListenerOptions): void
    removeEventListener(type: string, listener: DOM.EventListener | null, options?: boolean | { capture?: boolean }): void
    dispatchEvent(event: Event): boolean
  }

  var Event: { new(type: string, init?: { bubbles?: boolean; cancelable?: boolean; composed?: boolean }): Event }

  function setTimeout<Args extends unknown[]>(callback: (...args: Args) => void, delay?: number, ...args: Args): number | object
  function clearTimeout(id?: ReturnType<typeof setTimeout>): void
  function setInterval<Args extends unknown[]>(callback: (...args: Args) => void, delay?: number, ...args: Args): number | object
  function clearInterval(id?: ReturnType<typeof setInterval>): void

  interface Node extends DOM.DOMNode {}
  interface Element extends DOM.Element {}
  interface HTMLElement extends DOM.Element {}
  interface HTMLDivElement extends DOM.Element {}
  interface HTMLButtonElement extends DOM.Element {}
  interface HTMLInputElement extends DOM.InputElement {}
  interface HTMLTextAreaElement extends DOM.InputElement {}
  interface HTMLDialogElement extends DOM.DialogElement {}
  interface HTMLCanvasElement extends DOM.Element {
    width: number
    height: number
  }
  interface HTMLFormElement extends DOM.FormElement {}
  interface HTMLSelectElement extends DOM.SelectElement {}
  interface HTMLImageElement extends DOM.ImageElement {}
  interface HTMLVideoElement extends DOM.VideoElement {}
  interface SVGElement extends DOM.Element {}
  interface Document extends DOM.Document {}
  interface ViewTransition extends DOM.ViewTransition {}
  interface Window extends DOM.Window, Pick<typeof globalThis, Extract<Exclude<DOMGlobal, keyof DOM.Window>, keyof typeof globalThis>> {}
  interface Storage extends DOM.Storage {}
  interface MediaQueryList extends DOM.MediaQuery {}
  interface DOMRectReadOnly extends DOM.Rect {}
  interface DOMRect extends DOM.Rect {
    x: number
    y: number
    width: number
    height: number
  }
  interface DOMRectList extends DOM.List<DOMRect> {}

  var window: Window
  var self: Window
  var document: Document
  var localStorage: Storage
  var innerWidth: number
  var innerHeight: number
  var outerWidth: number
  var outerHeight: number
  var devicePixelRatio: number
  var scrollX: number
  var scrollY: number
  var pageXOffset: number
  var pageYOffset: number
  var Node: ElementInterface<Node>
  var Element: ElementInterface<Element>
  var HTMLElement: ElementInterface<HTMLElement>
  var HTMLInputElement: ElementInterface<HTMLInputElement>
  var HTMLTextAreaElement: ElementInterface<HTMLTextAreaElement>
  var HTMLDialogElement: ElementInterface<HTMLDialogElement>
  var HTMLCanvasElement: ElementInterface<HTMLCanvasElement>
  var MediaQueryList: { readonly prototype: MediaQueryList }
  var DOMRectList: { readonly prototype: DOMRectList }
  var ResizeObserverEntry: { readonly prototype: ResizeObserverEntry }
  var IntersectionObserverEntry: { readonly prototype: IntersectionObserverEntry }
  var MutationRecord: { readonly prototype: MutationRecord }
  var DOMRect: { new(x?: number, y?: number, width?: number, height?: number): DOMRect }
  var DOMRectReadOnly: { new(x?: number, y?: number, width?: number, height?: number): DOMRectReadOnly }

  function matchMedia(query: string): MediaQueryList
  function getComputedStyle(element: Element): DOM.ComputedStyle
  function scrollTo(options: DOM.ScrollOptions): void
  function scrollTo(x: number, y: number): void
  function addEventListener(...args: Parameters<EventTarget['addEventListener']>): void
  function removeEventListener(...args: Parameters<EventTarget['removeEventListener']>): void
  function dispatchEvent(event: Event): boolean
  function requestAnimationFrame(callback: (time: number) => void): number
  function cancelAnimationFrame(id: number): void

  interface UIEvent extends Event { readonly detail: number }
  interface MouseEvent extends UIEvent, DOM.MouseEvent {}
  interface PointerEvent extends MouseEvent, DOM.PointerEvent {}
  interface WheelEvent extends MouseEvent, DOM.WheelEvent {}
  interface KeyboardEvent extends UIEvent, DOM.KeyboardEvent {}
  interface FocusEvent extends UIEvent, DOM.FocusEvent {}
  interface Touch extends DOM.Touch {}
  interface TouchEvent extends UIEvent, DOM.TouchEvent {}
  interface InputEvent extends UIEvent, DOM.InputEvent {}
  interface CompositionEvent extends UIEvent { readonly data: string }
  interface SubmitEvent extends Event, DOM.SubmitEvent {}
  interface ToggleEvent extends Event, DOM.ToggleEvent {}
  interface AnimationEvent extends Event, DOM.AnimationEvent {}
  interface TransitionEvent extends Event, DOM.TransitionEvent {}
  interface MediaQueryListEvent extends Event {
    readonly matches: boolean
    readonly media: string
  }

  type OneEventConstructor<Instance, Init = Instance> = {
    new(type: string, init?: Partial<Init> & { bubbles?: boolean; cancelable?: boolean; composed?: boolean }): Instance
  }
  var UIEvent: OneEventConstructor<UIEvent>
  var MouseEvent: OneEventConstructor<MouseEvent>
  var PointerEvent: OneEventConstructor<PointerEvent>
  var WheelEvent: OneEventConstructor<WheelEvent>
  var KeyboardEvent: OneEventConstructor<KeyboardEvent>
  var FocusEvent: OneEventConstructor<FocusEvent>
  var TouchEvent: OneEventConstructor<TouchEvent>
  var Touch: { new(init: { identifier: number; target: EventTarget } & Partial<Touch>): Touch }
  var InputEvent: OneEventConstructor<InputEvent>
  var CompositionEvent: OneEventConstructor<CompositionEvent>
  var SubmitEvent: OneEventConstructor<SubmitEvent>
  var ToggleEvent: OneEventConstructor<ToggleEvent>
  var AnimationEvent: OneEventConstructor<AnimationEvent>
  var TransitionEvent: OneEventConstructor<TransitionEvent>
  var MediaQueryListEvent: OneEventConstructor<MediaQueryListEvent>

  interface ResizeObserverSize {
    readonly inlineSize: number
    readonly blockSize: number
  }
  interface ResizeObserverEntry {
    readonly target: Element
    readonly contentRect: DOMRectReadOnly
    readonly borderBoxSize: readonly ResizeObserverSize[]
    readonly contentBoxSize: readonly ResizeObserverSize[]
    readonly devicePixelContentBoxSize: readonly ResizeObserverSize[]
  }
  interface ResizeObserver {
    observe(target: Element, options?: { box?: 'border-box' | 'content-box' | 'device-pixel-content-box' }): void
    unobserve(target: Element): void
    disconnect(): void
  }
  var ResizeObserver: { new(callback: (entries: ResizeObserverEntry[], observer: ResizeObserver) => void): ResizeObserver }

  interface IntersectionObserverEntry {
    readonly target: Element
    readonly boundingClientRect: DOMRectReadOnly
    readonly intersectionRect: DOMRectReadOnly
    readonly rootBounds: DOMRectReadOnly | null
    readonly isIntersecting: boolean
    readonly intersectionRatio: number
    readonly time: number
  }
  interface IntersectionObserver {
    observe(target: Element): void
    unobserve(target: Element): void
    disconnect(): void
    takeRecords(): IntersectionObserverEntry[]
  }
  var IntersectionObserver: {
    new(callback: (entries: IntersectionObserverEntry[], observer: IntersectionObserver) => void, options?: {
      root?: Element | null
      rootMargin?: string
      threshold?: number | number[]
    }): IntersectionObserver
  }

  interface MutationRecord {
    readonly type: 'attributes' | 'characterData' | 'childList'
    readonly target: Node
    readonly addedNodes: DOM.List<Node>
    readonly removedNodes: DOM.List<Node>
    readonly attributeName: string | null
    readonly oldValue: string | null
  }
  interface MutationObserver {
    observe(target: Node, options?: {
      attributes?: boolean
      attributeOldValue?: boolean
      attributeFilter?: string[]
      characterData?: boolean
      characterDataOldValue?: boolean
      childList?: boolean
      subtree?: boolean
    }): void
    disconnect(): void
    takeRecords(): MutationRecord[]
  }
  var MutationObserver: { new(callback: (records: MutationRecord[], observer: MutationObserver) => void): MutationObserver }
}
