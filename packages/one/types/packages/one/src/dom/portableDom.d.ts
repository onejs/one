import type { CSSProperties } from "../jsx.js"

export namespace DOM {
  interface Rect {
    readonly x: number
    readonly y: number
    readonly width: number
    readonly height: number
    readonly top: number
    readonly right: number
    readonly bottom: number
    readonly left: number
    toJSON(): Record<string, number>
  }

  // what every animation getAnimations() answers carries, CSS and script alike
  interface Animation {
    readonly effect: { getComputedTiming(): { endTime?: number } } | null
    readonly finished: Promise<Animation>
  }

  interface List<Item> extends Iterable<Item> {
    readonly length: number
    readonly [index: number]: Item
    item(index: number): Item | null
    forEach(callback: (item: Item, index: number, list: List<Item>) => void): void
  }

  type EventListener =
    | ((event: globalThis.Event) => void)
    | { handleEvent(event: globalThis.Event): void }

  interface EventListenerOptions {
    capture?: boolean
    once?: boolean
    passive?: boolean
    signal?: globalThis.EventTarget & { readonly aborted: boolean }
  }

  interface Event<Target = Element> {
    readonly type: string
    readonly target: globalThis.EventTarget | null
    readonly currentTarget: Target
    readonly bubbles: boolean
    readonly cancelable: boolean
    readonly defaultPrevented: boolean
    readonly timeStamp: number
    readonly isTrusted: boolean
    readonly nativeEvent: globalThis.Event
    preventDefault(): void
    stopPropagation(): void
    isDefaultPrevented(): boolean
    isPropagationStopped(): boolean
  }

  interface MouseEvent {
    readonly clientX: number
    readonly clientY: number
    readonly pageX: number
    readonly pageY: number
    readonly button: number
    readonly buttons: number
    readonly detail: number
    readonly altKey: boolean
    readonly ctrlKey: boolean
    readonly metaKey: boolean
    readonly shiftKey: boolean
  }

  interface PointerEvent extends MouseEvent {
    readonly pointerId: number
    readonly pointerType: string
    readonly isPrimary: boolean
    readonly pressure: number
  }

  interface ScrollEvent {
    readonly userInitiated?: boolean
  }

  interface WheelEvent extends MouseEvent {
    readonly deltaX: number
    readonly deltaY: number
    readonly deltaZ: number
    readonly deltaMode: number
  }

  interface KeyboardEvent {
    readonly key: string
    readonly code: string
    readonly repeat: boolean
    readonly isComposing: boolean
    readonly altKey: boolean
    readonly ctrlKey: boolean
    readonly metaKey: boolean
    readonly shiftKey: boolean
    getModifierState(key: string): boolean
  }

  interface Touch {
    readonly identifier: number
    readonly clientX: number
    readonly clientY: number
    readonly pageX: number
    readonly pageY: number
  }

  interface TouchEvent {
    readonly touches: ArrayLike<Touch>
    readonly targetTouches: ArrayLike<Touch>
    readonly changedTouches: ArrayLike<Touch>
  }

  interface InputEvent {
    readonly data: string | null
    readonly inputType: string
    readonly isComposing: boolean
  }

  interface ClipboardDataItem {
    readonly kind: string
    readonly type: string
    getAsFile(): File | null
    getAsString(callback: ((text: string) => void) | null): void
  }

  // the pasted text and files in clipboard order, through DataTransfer's members
  interface ClipboardEvent {
    readonly clipboardData: {
      readonly types: readonly string[]
      readonly files: ArrayLike<File> & Iterable<File>
      readonly items: ArrayLike<ClipboardDataItem> & Iterable<ClipboardDataItem>
      getData(format: string): string
    }
  }

  interface FocusEvent {
    readonly relatedTarget: globalThis.EventTarget | null
  }

  interface SubmitEvent {
    readonly submitter: Element | null
  }

  interface ToggleEvent {
    readonly oldState: string
    readonly newState: string
  }

  // elapsedTime is in seconds
  interface AnimationEvent {
    readonly animationName: string
    readonly elapsedTime: number
    readonly pseudoElement: string
  }

  interface TransitionEvent {
    readonly propertyName: string
    readonly elapsedTime: number
    readonly pseudoElement: string
  }

  type ComputedStyle = Readonly<{
    [Key in Exclude<keyof CSSProperties, `--${string}`>]: string
  }> & { getPropertyValue(name: string): string; getPropertyPriority(name: string): string }

  type InlineStyle = CSSProperties & {
    cssText: string
    getPropertyValue(name: string): string
    getPropertyPriority(name: string): string
    setProperty(name: string, value: string | null, priority?: string): void
    removeProperty(name: string): string
  }

  type ScrollOptions = { top?: number; left?: number; behavior?: 'auto' | 'instant' | 'smooth' }

  interface DOMNode extends globalThis.EventTarget {
    readonly nodeType: number
    readonly nodeName: string
    readonly parentNode: DOMNode | null
  }

  interface Element extends DOMNode {
    readonly tagName: string
    readonly textContent: string | null
    readonly parentElement: Element | null
    readonly ownerDocument: Document
    readonly children: List<Element>
    readonly style: InlineStyle
    readonly dataset: Record<string, string | undefined>
    readonly clientWidth: number
    readonly clientHeight: number
    readonly scrollWidth: number
    readonly scrollHeight: number
    scrollTop: number
    scrollLeft: number
    id: string
    className: string
    getBoundingClientRect(): Rect
    getClientRects(): List<Rect>
    getAttribute(name: string): string | null
    hasAttribute(name: string): boolean
    setAttribute(name: string, value: string): void
    removeAttribute(name: string): void
    querySelector(selector: string): Element | null
    querySelectorAll(selector: string): List<Element>
    closest(selector: string): Element | null
    matches(selector: string): boolean
    contains(other: DOMNode | null): boolean
    focus(options?: { preventScroll?: boolean }): void
    blur(): void
    click(): void
    scrollTo(options: ScrollOptions): void
    scrollTo(x: number, y: number): void
    scrollBy(options: ScrollOptions): void
    scrollBy(x: number, y: number): void
    scrollIntoView(options?: boolean | { block?: string; inline?: string; behavior?: ScrollOptions['behavior'] }): void
    setPointerCapture(id: number): void
    releasePointerCapture(id: number): void
    hasPointerCapture(id: number): boolean
    getAnimations(options?: { subtree?: boolean }): Animation[]
  }

  interface InputElement extends Element {
    value: string
    checked: boolean
    indeterminate: boolean
    selectionStart: number | null
    selectionEnd: number | null
    selectionDirection: string | null
    select(): void
    setSelectionRange(start: number | null, end: number | null, direction?: string): void
    setRangeText(replacement: string, start?: number, end?: number, selectMode?: string): void
    checkValidity(): boolean
    reportValidity(): boolean
    setCustomValidity(message: string): void
  }

  interface DialogElement extends Element {
    readonly open: boolean
    returnValue: string
    show(): void
    showModal(): void
    close(returnValue?: string): void
  }

  interface FormElement extends Element {
    requestSubmit(submitter?: Element): void
    reset(): void
    checkValidity(): boolean
    reportValidity(): boolean
  }

  interface SelectElement extends Element {
    value: string
    selectedIndex: number
    readonly options: List<Element>
  }

  interface ImageElement extends Element {
    readonly naturalWidth: number
    readonly naturalHeight: number
    readonly complete: boolean
  }

  interface VideoElement extends Element {
    currentTime: number
    muted: boolean
    loop: boolean
    readonly duration: number
    readonly videoWidth: number
    readonly videoHeight: number
    readonly paused: boolean
    readonly ended: boolean
    play(): Promise<void>
    pause(): void
  }

  interface ElementByTag {
    dialog: DialogElement
    form: FormElement
    img: ImageElement
    input: InputElement
    select: SelectElement
    textarea: InputElement
    video: VideoElement
  }

  interface ViewTransition {
    readonly ready: Promise<void>
    readonly finished: Promise<void>
    readonly updateCallbackDone: Promise<void>
    skipTransition(): void
  }

  interface Document extends DOMNode {
    readonly activeElement: Element | null
    // the window the document renders in; a secondary desktop window has its own
    readonly defaultView: Window | null
    readonly body: Element | null
    readonly documentElement: Element | null
    readonly scrollingElement: Element | null
    readonly hidden: boolean
    readonly visibilityState: 'visible' | 'hidden'
    getElementById(id: string): Element | null
    querySelector(selector: string): Element | null
    querySelectorAll(selector: string): List<Element>
    elementFromPoint(x: number, y: number): Element | null
    startViewTransition(
      options?: (() => unknown) | { update?: () => unknown; types?: string[] },
    ): ViewTransition
  }

  interface MediaQuery extends globalThis.EventTarget {
    readonly matches: boolean
    readonly media: string
  }

  interface Storage {
    readonly length: number
    key(index: number): string | null
    getItem(key: string): string | null
    setItem(key: string, value: string): void
    removeItem(key: string): void
    clear(): void
  }

  interface Window extends globalThis.EventTarget {
    readonly window: Window
    readonly self: Window
    readonly document: Document
    readonly localStorage: Storage
    readonly innerWidth: number
    readonly innerHeight: number
    readonly outerWidth: number
    readonly outerHeight: number
    readonly devicePixelRatio: number
    readonly scrollX: number
    readonly scrollY: number
    readonly pageXOffset: number
    readonly pageYOffset: number
    matchMedia(query: string): MediaQuery
    getComputedStyle(element: Element): ComputedStyle
    scrollTo: Element['scrollTo']
  }
}
