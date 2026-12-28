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

  interface Event extends DOM.EventPhases {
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

  var Event: DOM.EventPhases & { new(type: string, init?: { bubbles?: boolean; cancelable?: boolean; composed?: boolean }): Event }

  function setTimeout<Args extends unknown[]>(callback: (...args: Args) => void, delay?: number, ...args: Args): number | object
  function clearTimeout(id?: ReturnType<typeof setTimeout>): void
  function setInterval<Args extends unknown[]>(callback: (...args: Args) => void, delay?: number, ...args: Args): number | object
  function clearInterval(id?: ReturnType<typeof setInterval>): void

  interface Node extends DOM.DOMNode {}
  interface ChildNode extends DOM.ChildNode {}
  interface Element extends DOM.Element {}
  interface HTMLElement extends DOM.Element {}
  interface HTMLDivElement extends DOM.Element {}
  interface HTMLButtonElement extends DOM.Maybe<DOM.ButtonElement> {}
  interface HTMLAnchorElement extends DOM.Maybe<DOM.AnchorElement> {}
  interface HTMLDetailsElement extends DOM.Maybe<DOM.DetailsElement> {}
  interface HTMLFieldSetElement extends DOM.Maybe<DOM.FieldSetElement> {}
  interface HTMLIFrameElement extends DOM.Maybe<DOM.IFrameElement> {}
  interface HTMLLabelElement extends DOM.Maybe<DOM.LabelElement> {}
  interface HTMLOptGroupElement extends DOM.Maybe<DOM.OptGroupElement> {}
  interface HTMLOptionElement extends DOM.Maybe<DOM.OptionElement> {}
  interface HTMLOutputElement extends DOM.Maybe<DOM.FormControl> {}
  interface HTMLProgressElement extends DOM.Maybe<DOM.ProgressElement> {}
  interface HTMLTableElement extends DOM.Maybe<DOM.TableElement> {}
  interface HTMLTableSectionElement extends DOM.Maybe<DOM.TableSectionElement> {}
  interface HTMLTableRowElement extends DOM.Maybe<DOM.TableRowElement> {}
  interface HTMLTableCellElement extends DOM.Maybe<DOM.TableCellElement> {}
  interface HTMLInputElement extends DOM.InputElement {}
  interface HTMLTextAreaElement extends DOM.TextAreaElement {}
  interface HTMLDialogElement extends DOM.DialogElement {}
  interface HTMLCanvasElement extends DOM.CanvasElement {}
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
  interface Navigator extends DOM.Navigator {}
  interface Clipboard extends DOM.Clipboard {}
  interface ClipboardItem extends DOM.ClipboardItem {}
  interface VirtualKeyboard extends DOM.VirtualKeyboard {}
  interface Screen extends DOM.Screen {}
  interface Selection extends DOM.Selection {}
  interface Range extends DOM.Range {}
  interface FileList extends DOM.FileList {}
  interface DOMTokenList extends DOM.TokenList {}
  interface ValidityState extends DOM.ValidityState {}
  interface Animation extends DOM.ScriptAnimation {}
  interface Keyframe extends DOM.Keyframe {}
  interface PropertyIndexedKeyframes extends DOM.PropertyIndexedKeyframes {}
  interface KeyframeAnimationOptions extends DOM.KeyframeAnimationOptions {}
  interface DOMRectReadOnly extends DOM.Rect {}
  interface DOMRect extends DOM.Rect {
    x: number
    y: number
    width: number
    height: number
  }
  interface DOMRectList extends DOM.List<DOMRect> {}
  interface DOMMatrixReadOnly extends DOM.Matrix {}

  var window: Window
  var self: Window
  var parent: Window
  var screen: Screen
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
  var HTMLButtonElement: ElementInterface<HTMLButtonElement>
  var HTMLInputElement: ElementInterface<HTMLInputElement>
  var HTMLTextAreaElement: ElementInterface<HTMLTextAreaElement>
  var HTMLDialogElement: ElementInterface<HTMLDialogElement>
  var HTMLCanvasElement: ElementInterface<HTMLCanvasElement>
  var MediaQueryList: { readonly prototype: MediaQueryList }
  var Storage: { readonly prototype: Storage }
  var Range: { new(): Range }
  // Apple platforms and browsers
  var ClipboardItem: {
    new(items: Record<string, Blob | string | Promise<Blob | string>>, options?: {
      presentationStyle?: ClipboardItem['presentationStyle']
    }): ClipboardItem
    supports(type: string): boolean
  } | undefined
  var DOMRectList: { readonly prototype: DOMRectList }
  var ResizeObserverEntry: { readonly prototype: ResizeObserverEntry }
  var IntersectionObserverEntry: { readonly prototype: IntersectionObserverEntry }
  var MutationRecord: { readonly prototype: MutationRecord }
  var DOMRect: { new(x?: number, y?: number, width?: number, height?: number): DOMRect }
  var DOMRectReadOnly: { new(x?: number, y?: number, width?: number, height?: number): DOMRectReadOnly }
  var DOMMatrixReadOnly: { new(init?: string | number[]): DOMMatrixReadOnly }

  function matchMedia(query: string): MediaQueryList
  function getComputedStyle(element: Element): DOM.ComputedStyle
  function getSelection(): Selection | null
  function scrollTo(options: DOM.ScrollOptions): void
  function scrollTo(x: number, y: number): void
  function addEventListener(...args: Parameters<EventTarget['addEventListener']>): void
  function removeEventListener(...args: Parameters<EventTarget['removeEventListener']>): void
  function dispatchEvent(event: Event): boolean
  function requestAnimationFrame(callback: (time: number) => void): number
  function cancelAnimationFrame(id: number): void

  interface UIEvent extends Event, DOM.ListenerUIEvent {}
  interface MouseEvent extends UIEvent, DOM.ListenerMouseEvent {}
  interface PointerEvent extends MouseEvent, DOM.ListenerPointerEvent {}
  interface WheelEvent extends MouseEvent, DOM.WheelEvent {}
  interface KeyboardEvent extends UIEvent, DOM.KeyboardEvent {}
  interface FocusEvent extends UIEvent, DOM.FocusEvent {}
  interface Touch extends DOM.ListenerTouch {}
  interface TouchEvent extends UIEvent, DOM.ListenerTouchEvent {}
  interface InputEvent extends UIEvent, DOM.InputEvent {}
  interface CompositionEvent extends UIEvent { readonly data: string }
  interface ClipboardEvent extends Event, DOM.ListenerClipboardEvent {}
  interface PromiseRejectionEvent extends Event, DOM.PromiseRejectionEvent {}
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
  var ClipboardEvent: OneEventConstructor<ClipboardEvent>
  var PromiseRejectionEvent: {
    new(type: string, init: {
      promise: Promise<unknown>
      reason?: unknown
      bubbles?: boolean
      cancelable?: boolean
      composed?: boolean
    }): PromiseRejectionEvent
  }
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
  interface IntersectionObserver extends DOM.IntersectionOptions {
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

  interface MutationRecord extends DOM.MutationPlace {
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
