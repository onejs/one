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

  interface Keyframe {
    offset?: number | null
    easing?: string
    [property: string]: string | number | null | undefined
  }

  interface PropertyIndexedKeyframes {
    offset?: number | (number | null)[]
    easing?: string | string[]
    [property: string]: string | string[] | number | null | (number | null)[] | undefined
  }

  interface KeyframeAnimationOptions {
    id?: string
    delay?: number
    direction?: 'normal' | 'reverse' | 'alternate' | 'alternate-reverse'
    duration?: number | 'auto'
    easing?: string
    fill?: 'none' | 'forwards' | 'backwards' | 'both' | 'auto'
    iterations?: number
  }

  // what animate() answers
  interface ScriptAnimation extends Animation {
    readonly id: string
    readonly finished: Promise<ScriptAnimation>
    readonly playState: 'idle' | 'running' | 'paused' | 'finished'
    currentTime: number | null
    playbackRate: number
    onfinish: ((event: globalThis.Event) => void) | null
    oncancel: ((event: globalThis.Event) => void) | null
    play(): void
    pause(): void
    finish(): void
    cancel(): void
    reverse(): void
  }

  interface List<Item> extends Iterable<Item> {
    readonly length: number
    readonly [index: number]: Item
    item(index: number): Item | null
    forEach(callback: (item: Item, index: number, list: List<Item>) => void): void
  }

  interface NodeList<Item> extends List<Item> {
    entries(): IterableIterator<[number, Item]>
    keys(): IterableIterator<number>
    values(): IterableIterator<Item>
  }

  interface Collection<Item> extends Iterable<Item> {
    readonly length: number
    readonly [index: number]: Item
    item(index: number): Item | null
    namedItem(name: string): Item | null
  }

  interface TokenList extends Iterable<string> {
    readonly length: number
    readonly [index: number]: string
    value: string
    item(index: number): string | null
    contains(token: string): boolean
    add(...tokens: string[]): void
    remove(...tokens: string[]): void
    toggle(token: string, force?: boolean): boolean
    replace(token: string, replacement: string): boolean
    supports(token: string): boolean
    entries(): IterableIterator<[number, string]>
    keys(): IterableIterator<number>
    values(): IterableIterator<string>
    forEach(callback: (token: string, index: number, list: TokenList) => void): void
    toString(): string
  }

  interface FileList extends Iterable<File> {
    readonly length: number
    readonly [index: number]: File
    item(index: number): File | null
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
    readonly eventPhase: number
    readonly timeStamp: number
    readonly isTrusted: boolean
    readonly nativeEvent: globalThis.Event
    preventDefault(): void
    stopPropagation(): void
    isDefaultPrevented(): boolean
    isPropagationStopped(): boolean
  }

  interface EventPhases {
    readonly NONE: 0
    readonly CAPTURING_PHASE: 1
    readonly AT_TARGET: 2
    readonly BUBBLING_PHASE: 3
  }

  interface UIEvent {
    readonly detail: number
  }

  interface Modifiers {
    readonly altKey: boolean
    readonly ctrlKey: boolean
    readonly metaKey: boolean
    readonly shiftKey: boolean
    getModifierState(key: string): boolean
  }

  interface MouseEvent extends UIEvent, Modifiers {
    readonly clientX: number
    readonly clientY: number
    readonly pageX: number
    readonly pageY: number
    readonly screenX: number
    readonly screenY: number
    readonly movementX: number
    readonly movementY: number
    readonly button: number
    readonly buttons: number
    readonly relatedTarget: globalThis.EventTarget | null
  }

  interface PointerEvent extends MouseEvent {
    readonly pointerId: number
    readonly pointerType: string
    readonly isPrimary: boolean
    readonly width: number
    readonly height: number
    readonly pressure: number
    readonly tangentialPressure: number
    readonly tiltX: number
    readonly tiltY: number
    readonly twist: number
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

  interface KeyboardEvent extends UIEvent, Modifiers {
    readonly key: string
    readonly code: string
    readonly location: number
    readonly repeat: boolean
    readonly isComposing: boolean
  }

  interface Touch {
    readonly identifier: number
    readonly target: globalThis.EventTarget
    readonly clientX: number
    readonly clientY: number
    readonly pageX: number
    readonly pageY: number
    readonly screenX: number
    readonly screenY: number
  }

  interface TouchList<Item> {
    readonly length: number
    readonly [index: number]: Item
    item(index: number): Item | null
  }

  interface TouchEvent extends UIEvent, Modifiers {
    readonly touches: TouchList<Touch>
    readonly targetTouches: TouchList<Touch>
    readonly changedTouches: TouchList<Touch>
  }

  // what a listener's event holds and a handler's, typed as React's, does not. the global
  // interfaces extend these, so a member that an app declares on one of them stands
  interface ListenerUIEvent extends UIEvent {
    readonly view: globalThis.Window | null
  }

  interface ListenerMouseEvent extends MouseEvent {
    readonly offsetX: number
    readonly offsetY: number
    readonly x: number
    readonly y: number
  }

  interface ListenerPointerEvent extends PointerEvent {
    getCoalescedEvents(): globalThis.PointerEvent[]
    getPredictedEvents(): globalThis.PointerEvent[]
  }

  interface ListenerTouch extends Touch {
    readonly radiusX: number
    readonly radiusY: number
    readonly rotationAngle: number
    readonly force: number
  }

  interface ListenerTouchEvent extends TouchEvent {
    readonly touches: TouchList<globalThis.Touch>
    readonly targetTouches: TouchList<globalThis.Touch>
    readonly changedTouches: TouchList<globalThis.Touch>
  }

  interface ListenerClipboardEvent {
    readonly clipboardData: ClipboardEvent['clipboardData'] | null
  }

  interface PromiseRejectionEvent {
    readonly promise: Promise<unknown>
    readonly reason: unknown
  }

  interface IntersectionOptions {
    readonly root: globalThis.Element | null
    readonly rootMargin: string
    readonly scrollMargin: string
    readonly thresholds: readonly number[]
  }

  interface MutationPlace {
    readonly previousSibling: globalThis.Node | null
    readonly nextSibling: globalThis.Node | null
    readonly attributeNamespace: string | null
  }

  interface Matrix {
    readonly a: number
    readonly b: number
    readonly c: number
    readonly d: number
    readonly e: number
    readonly f: number
    readonly m11: number
    readonly m12: number
    readonly m13: number
    readonly m14: number
    readonly m21: number
    readonly m22: number
    readonly m23: number
    readonly m24: number
    readonly m31: number
    readonly m32: number
    readonly m33: number
    readonly m34: number
    readonly m41: number
    readonly m42: number
    readonly m43: number
    readonly m44: number
    readonly is2D: boolean
    readonly isIdentity: boolean
    toFloat32Array(): Float32Array
    toFloat64Array(): Float64Array
    toString(): string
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
    readonly length: number
    item(index: number): string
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

  // an element or its text
  interface ChildNode extends DOMNode {
    nodeValue: string | null
    textContent: string | null
    readonly isConnected: boolean
    readonly ownerDocument: Document
    readonly parentElement: Element | null
    readonly childNodes: NodeList<ChildNode>
    readonly firstChild: ChildNode | null
    readonly lastChild: ChildNode | null
    contains(other: DOMNode | null): boolean
    compareDocumentPosition(other: DOMNode): number
  }

  interface Element extends ChildNode {
    onclick: ((this: Element, event: globalThis.PointerEvent) => unknown) | null
    onscroll: ((this: Element, event: globalThis.Event) => unknown) | null
    onscrollend: ((this: Element, event: globalThis.Event) => unknown) | null
    readonly tagName: string
    readonly children: List<Element>
    readonly childElementCount: number
    readonly firstElementChild: Element | null
    readonly lastElementChild: Element | null
    readonly previousElementSibling: Element | null
    readonly nextElementSibling: Element | null
    readonly style: InlineStyle
    readonly dataset: Record<string, string | undefined>
    readonly classList: TokenList
    readonly offsetParent: OffsetParent | null
    readonly offsetLeft: number
    readonly offsetTop: number
    readonly offsetWidth: number
    readonly offsetHeight: number
    readonly clientLeft: number
    readonly clientTop: number
    readonly clientWidth: number
    readonly clientHeight: number
    readonly scrollWidth: number
    readonly scrollHeight: number
    scrollTop: number
    scrollLeft: number
    id: string
    className: string
    dir: string
    hidden: boolean
    inert: boolean
    tabIndex: number
    readonly autocapitalize: string
    readonly autocorrect: boolean
    readonly enterKeyHint: string
    readonly inputMode: string
    readonly spellcheck: boolean
    getBoundingClientRect(): Rect
    getClientRects(): List<Rect>
    getAttribute(name: string): string | null
    getAttributeNames(): string[]
    hasAttribute(name: string): boolean
    hasAttributes(): boolean
    setAttribute(name: string, value: string): void
    removeAttribute(name: string): void
    toggleAttribute(name: string, force?: boolean): boolean
    querySelector(selector: string): Element | null
    querySelectorAll(selector: string): NodeList<Element>
    closest(selector: string): Element | null
    matches(selector: string): boolean
    checkVisibility(options?: {
      checkOpacity?: boolean
      checkVisibilityCSS?: boolean
      opacityProperty?: boolean
      visibilityProperty?: boolean
    }): boolean
    focus(options?: { preventScroll?: boolean }): void
    blur(): void
    click(): void
    showPopover(options?: { source?: Element }): void
    hidePopover(): void
    togglePopover(force?: boolean): boolean
    scroll(options: ScrollOptions): void
    scroll(x: number, y: number): void
    scrollTo(options: ScrollOptions): void
    scrollTo(x: number, y: number): void
    scrollBy(options: ScrollOptions): void
    scrollBy(x: number, y: number): void
    scrollIntoView(options?: boolean | { block?: string; inline?: string; behavior?: ScrollOptions['behavior'] }): void
    setPointerCapture(id: number): void
    releasePointerCapture(id: number): void
    hasPointerCapture(id: number): boolean
    animate(
      keyframes: Keyframe[] | PropertyIndexedKeyframes | null,
      options?: number | KeyframeAnimationOptions,
    ): ScriptAnimation
    getAnimations(options?: { subtree?: boolean }): Animation[]
  }

  // what is missing is never there, so that the rest still passes for an element
  type Without<Missing extends keyof Element> = Omit<Element, Missing> & {
    readonly [Member in Missing]: never
  }

  // the page's own root, which plays html and body until the app renders them
  type PageElement = Without<
    | 'animate'
    | 'autocapitalize'
    | 'autocorrect'
    | 'checkVisibility'
    | 'childNodes'
    | 'compareDocumentPosition'
    | 'enterKeyHint'
    | 'firstChild'
    | 'hidePopover'
    | 'inputMode'
    | 'lastChild'
    | 'nodeValue'
    | 'showPopover'
    | 'spellcheck'
    | 'tabIndex'
    | 'togglePopover'
  >

  // an element, or the box of that root
  type OffsetParent = Without<
    Exclude<
      keyof Element,
      | 'id'
      | 'tagName'
      | 'isConnected'
      | `offset${string}`
      | `client${string}`
      | `scroll${string}`
      | 'getBoundingClientRect'
      | 'getClientRects'
    >
  >

  interface ValidityState {
    readonly badInput: boolean
    readonly customError: boolean
    readonly patternMismatch: boolean
    readonly rangeOverflow: boolean
    readonly rangeUnderflow: boolean
    readonly stepMismatch: boolean
    readonly tooLong: boolean
    readonly tooShort: boolean
    readonly typeMismatch: boolean
    readonly valid: boolean
    readonly valueMissing: boolean
  }

  // an app hands any element on as a link, a button or a table part, so what one of these
  // adds to an element may be missing from it
  type Maybe<Known extends Element> = Element & Partial<Omit<Known, keyof Element>>

  interface FormControl extends Element {
    readonly name: string
    readonly validity: ValidityState
    readonly validationMessage: string
    readonly willValidate: boolean
    checkValidity(): boolean
    reportValidity(): boolean
    setCustomValidity(message: string): void
  }

  // a control a label can name
  interface LabeledControl extends FormControl {
    readonly form: FormElement | null
    readonly labels: NodeList<LabelElement> | null
  }

  interface LabelElement extends Element {
    readonly control: Element | null
    readonly htmlFor: string
  }

  interface ButtonElement extends LabeledControl {
    readonly disabled: boolean
  }

  interface FieldSetElement extends FormControl {
    readonly disabled: boolean
  }

  interface InputElement extends LabeledControl {
    readonly autocomplete: string
    readonly defaultChecked: boolean
    readonly defaultValue: string
    readonly disabled: boolean
    readonly maxLength: number
    readonly minLength: number
    readonly readOnly: boolean
    files: FileList | null
    value: string
    checked: boolean
    indeterminate: boolean
    selectionStart: number | null
    selectionEnd: number | null
    selectionDirection: string | null
    select(): void
    setSelectionRange(start: number | null, end: number | null, direction?: string): void
    setRangeText(replacement: string, start?: number, end?: number, selectMode?: string): void
    // opens the picker of a file input
    showPicker(): void
  }

  interface TextAreaElement
    extends Omit<InputElement, 'checked' | 'defaultChecked' | 'indeterminate' | 'files' | 'showPicker'> {
    readonly rows?: number
  }

  interface DialogElement extends Element {
    open: boolean
    returnValue: string
    show(): void
    showModal(): void
    close(returnValue?: string): void
    requestClose(returnValue?: string): void
  }

  interface DetailsElement extends Element {
    readonly name: string
    open: boolean
  }

  interface AnchorElement extends Element {
    readonly download: string
    readonly href: string
    readonly rel: string
    readonly target: string
  }

  interface IFrameElement extends Element {
    readonly name: string
  }

  interface FormElement extends Element {
    readonly name: string
    readonly elements: List<Element>
    requestSubmit(submitter?: Element): void
    reset(): void
    checkValidity(): boolean
    reportValidity(): boolean
  }

  interface OptionElement extends Element {
    readonly disabled: boolean
    readonly index: number
    readonly value: string
    selected: boolean
  }

  interface OptGroupElement extends Element {
    readonly disabled: boolean
  }

  interface SelectElement extends LabeledControl {
    readonly autocomplete: string
    readonly disabled: boolean
    readonly options: List<OptionElement>
    value: string
    selectedIndex: number
  }

  interface ProgressElement extends Element {
    readonly position: number
    readonly value: number
  }

  interface TableElement extends Element {
    readonly caption: Element | null
    readonly tHead: TableSectionElement | null
    readonly tFoot: TableSectionElement | null
    readonly tBodies: Collection<TableSectionElement>
    readonly rows: Collection<TableRowElement>
  }

  interface TableSectionElement extends Element {
    readonly rows: Collection<TableRowElement>
  }

  interface TableRowElement extends Element {
    readonly rowIndex: number
    readonly sectionRowIndex: number
    readonly cells: Collection<TableCellElement>
  }

  interface TableCellElement extends Element {
    readonly cellIndex: number
    colSpan: number
    rowSpan: number
  }

  interface ImageElement extends Element {
    readonly naturalWidth: number
    readonly naturalHeight: number
    readonly complete: boolean
    readonly currentSrc: string
    decode(): Promise<void>
  }

  interface CanvasElement extends Element {
    width: number
    height: number
  }

  interface VideoElement extends Element {
    currentTime: number
    muted: boolean
    loop: boolean
    playsInline: boolean
    readonly duration: number
    readonly videoWidth: number
    readonly videoHeight: number
    readonly paused: boolean
    readonly ended: boolean
    readonly seeking: boolean
    play(): Promise<void>
    pause(): void
  }

  interface ElementByTag {
    a: Maybe<AnchorElement>
    button: Maybe<ButtonElement>
    canvas: Maybe<CanvasElement>
    details: Maybe<DetailsElement>
    dialog: DialogElement
    fieldset: Maybe<FieldSetElement>
    form: FormElement
    iframe: Maybe<IFrameElement>
    img: ImageElement
    input: InputElement
    label: Maybe<LabelElement>
    optgroup: Maybe<OptGroupElement>
    option: Maybe<OptionElement>
    output: Maybe<FormControl>
    progress: Maybe<ProgressElement>
    select: SelectElement
    table: Maybe<TableElement>
    tbody: Maybe<TableSectionElement>
    td: Maybe<TableCellElement>
    textarea: TextAreaElement
    tfoot: Maybe<TableSectionElement>
    th: Maybe<TableCellElement>
    thead: Maybe<TableSectionElement>
    tr: Maybe<TableRowElement>
    video: VideoElement
  }

  interface ViewTransition {
    readonly ready: Promise<void>
    readonly finished: Promise<void>
    readonly updateCallbackDone: Promise<void>
    skipTransition(): void
  }

  // a range's containers are null until it is set
  interface Range {
    readonly startContainer: ChildNode | null
    readonly startOffset: number
    readonly endContainer: ChildNode | null
    readonly endOffset: number
    readonly commonAncestorContainer: ChildNode | null
    readonly collapsed: boolean
    setStart(node: ChildNode, offset: number): void
    setEnd(node: ChildNode, offset: number): void
    selectNodeContents(node: ChildNode): void
    collapse(toStart?: boolean): void
    cloneRange(): Range
    toString(): string
  }

  interface Selection {
    readonly anchorNode: ChildNode | null
    readonly anchorOffset: number
    readonly focusNode: ChildNode | null
    readonly focusOffset: number
    readonly direction: string
    readonly isCollapsed: boolean
    readonly rangeCount: number
    readonly type: string
    getRangeAt(index: number): Range
    addRange(range: Range): void
    removeRange(range: Range): void
    removeAllRanges(): void
    selectAllChildren(node: ChildNode): void
    setBaseAndExtent(anchor: ChildNode, anchorOffset: number, focus: ChildNode, focusOffset: number): void
    collapse(node: ChildNode | null, offset?: number): void
    extend(node: ChildNode, offset?: number): void
    toString(): string
  }

  interface Document extends DOMNode {
    readonly activeElement: Element | null
    // the window the document renders in; a secondary desktop window has its own
    readonly defaultView: Window | null
    readonly body: PageElement | null
    readonly documentElement: PageElement | null
    readonly scrollingElement: PageElement | null
    readonly hidden: boolean
    readonly visibilityState: 'visible' | 'hidden'
    contains(other: DOMNode | null): boolean
    getElementById(id: string): Element | null
    querySelector(selector: string): Element | null
    querySelectorAll(selector: string): NodeList<Element>
    elementFromPoint(x: number, y: number): Element | null
    createRange(): Range
    getSelection(): Selection | null
    startViewTransition(
      options?: (() => unknown) | { update?: () => unknown; types?: string[] },
    ): ViewTransition
  }

  interface MediaQuery extends globalThis.EventTarget {
    readonly matches: boolean
    readonly media: string
    onchange: ((event: globalThis.MediaQueryListEvent) => void) | null
  }

  interface Screen {
    readonly width: number
    readonly height: number
  }

  interface ClipboardItem {
    readonly types: readonly string[]
    readonly presentationStyle: 'unspecified' | 'inline' | 'attachment'
    getType(type: string): Promise<Blob>
  }

  interface Clipboard {
    read(): Promise<ClipboardItem[]>
    readText(): Promise<string>
    write(items: ClipboardItem[]): Promise<void>
    writeText(text: string): Promise<void>
  }

  interface VirtualKeyboard extends globalThis.EventTarget {
    readonly boundingRect: Rect
    overlaysContent: boolean
    ongeometrychange: ((event: globalThis.Event) => void) | null
    show(): void
    hide(): void
  }

  interface Navigator {
    readonly hardwareConcurrency: number
    readonly platform: string
    readonly userAgent: string
    // Apple platforms and browsers
    readonly clipboard?: Clipboard | undefined
    // One's native hosts and Chromium
    readonly virtualKeyboard?: VirtualKeyboard | undefined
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
    readonly parent: Window
    readonly screen: Screen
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
    getSelection(): Selection | null
    scrollTo: Element['scrollTo']
  }
}
