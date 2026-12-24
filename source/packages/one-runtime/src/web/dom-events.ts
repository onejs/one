import { DomStep } from '../core/web/dom-route-record'
import type { NativeClipboardData } from './native-paste'

// the web's Event classes and one dispatch for the native DOM client. React DOM
// listens at its root container, so in Chromium an element's capture listeners
// run after every React capture handler and its bubble listeners before every
// React bubble handler; window and document wrap both. dispatch keeps that order.

type ListenerCallback = ((event: Event) => void) | { handleEvent(event: Event): void }
type ListenerOptions = {
  capture?: boolean
  once?: boolean
  passive?: boolean
  signal?: AbortSignal
}
type Listener = {
  type: string
  callback: ListenerCallback
  capture: boolean
  once: boolean
  passive: boolean
  removed: boolean
  changed?: () => void
  detachSignal?: () => void
}

// the parts of a mounted element the path walks
export type DOMPathNode = {
  parent: unknown
  dom?: { tag: string; props: object }
}

const listeners = new WeakMap<object, Listener[]>()

export function addListener(
  target: object,
  type: string,
  callback: ListenerCallback | null,
  options?: boolean | ListenerOptions,
  changed?: () => void,
) {
  if (!callback) return
  const init = typeof options === 'boolean' ? { capture: options } : (options ?? {})
  if (init.signal?.aborted) return
  const capture = !!init.capture
  let list = listeners.get(target)
  if (!list) {
    hasAnyListeners = true
    listeners.set(target, (list = []))
  }
  if (
    list.some((l) => l.type === type && l.callback === callback && l.capture === capture)
  )
    return
  const listener: Listener = {
    type,
    callback,
    capture,
    once: !!init.once,
    passive: !!init.passive,
    removed: false,
    changed,
  }
  list.push(listener)
  const signal = init.signal
  if (signal) {
    const abort = () => removeListener(target, listener)
    signal.addEventListener('abort', abort, { once: true })
    listener.detachSignal = () => signal.removeEventListener('abort', abort)
  }
  changed?.()
}

export function removeEventListenerFrom(
  target: object,
  type: string,
  callback: ListenerCallback | null,
  options?: boolean | { capture?: boolean },
) {
  const capture = typeof options === 'boolean' ? options : !!options?.capture
  const found = listeners
    .get(target)
    ?.find((l) => l.type === type && l.callback === callback && l.capture === capture)
  if (found) removeListener(target, found)
}

function removeListener(target: object, listener: Listener) {
  listener.removed = true
  const list = listeners.get(target)
  const index = list?.indexOf(listener) ?? -1
  if (index < 0) return
  list!.splice(index, 1)
  listener.detachSignal?.()
  listener.changed?.()
}

let hasAnyListeners = false

export function hasListener(target: object, type?: string) {
  if (!hasAnyListeners) return false
  const own = listeners.get(target)
  return type === undefined
    ? !!own?.length
    : !!own?.some((listener) => listener.type === type)
}

// whether a listener for the type can prevent its default
export function hasBlockingListener(target: object, type: string) {
  if (!hasAnyListeners) return false
  return !!listeners.get(target)?.some((l) => l.type === type && !l.passive)
}

// whether anything on the target listens for one of the types
export function listensFor(target: object, types: ReadonlySet<string>) {
  if (!hasAnyListeners) return false
  return !!listeners.get(target)?.some((l) => types.has(l.type))
}

export const PHASE = { none: 0, capturing: 1, atTarget: 2, bubbling: 3 } as const

export type EventInit = { bubbles?: boolean; cancelable?: boolean; composed?: boolean }

export class Event {
  static readonly NONE = 0
  static readonly CAPTURING_PHASE = 1
  static readonly AT_TARGET = 2
  static readonly BUBBLING_PHASE = 3
  readonly NONE = 0
  readonly CAPTURING_PHASE = 1
  readonly AT_TARGET = 2
  readonly BUBBLING_PHASE = 3
  type: string
  bubbles: boolean
  cancelable: boolean
  composed: boolean
  target: object | null = null
  currentTarget: object | null = null
  eventPhase: number = PHASE.none
  defaultPrevented = false
  isTrusted = false
  timeStamp = performance.now()
  // set while a passive listener runs, when preventDefault does nothing
  inPassiveListener = false
  propagationStopped = false
  immediatePropagationStopped = false
  // a routed event computes its path only when composedPath asks
  private eventPath: readonly object[] | (() => readonly object[]) = []
  get path(): readonly object[] {
    if (typeof this.eventPath === 'function') this.eventPath = this.eventPath()
    return this.eventPath
  }
  set path(path: readonly object[] | (() => readonly object[])) {
    this.eventPath = path
  }
  constructor(type: string, init?: EventInit) {
    if (arguments.length === 0) throw new TypeError('Event requires a type')
    this.type = String(type)
    this.bubbles = !!init?.bubbles
    this.cancelable = !!init?.cancelable
    this.composed = !!init?.composed
  }
  get srcElement() {
    return this.target
  }
  get returnValue() {
    return !this.defaultPrevented
  }
  set returnValue(value: boolean) {
    if (!value) this.preventDefault()
  }
  get cancelBubble() {
    return this.propagationStopped
  }
  set cancelBubble(value: boolean) {
    if (value) this.propagationStopped = true
  }
  get nativeEvent() {
    return this
  }
  composedPath() {
    return this.eventPhase === PHASE.none ? [] : [...this.path]
  }
  preventDefault() {
    if (this.cancelable && !this.inPassiveListener) this.defaultPrevented = true
  }
  stopPropagation() {
    this.propagationStopped = true
  }
  stopImmediatePropagation() {
    this.propagationStopped = this.immediatePropagationStopped = true
  }
  // React's synthetic event methods
  isDefaultPrevented() {
    return this.defaultPrevented
  }
  isPropagationStopped() {
    return this.propagationStopped
  }
  persist() {}
}

export type ErrorEventInit = EventInit & {
  message?: string
  filename?: string
  lineno?: number
  colno?: number
  error?: unknown
}

export class ErrorEvent extends Event {
  readonly message: string
  readonly filename: string
  readonly lineno: number
  readonly colno: number
  readonly error: unknown
  constructor(type: string, init?: ErrorEventInit) {
    super(type, init)
    this.message = init?.message ?? ''
    this.filename = init?.filename ?? ''
    this.lineno = init?.lineno ?? 0
    this.colno = init?.colno ?? 0
    this.error = init?.error
  }
}

export class PromiseRejectionEvent extends Event {
  readonly promise: Promise<unknown>
  readonly reason: unknown
  constructor(
    type: string,
    init: EventInit & { promise: Promise<unknown>; reason?: unknown },
  ) {
    super(type, init)
    this.promise = init.promise
    this.reason = init.reason
  }
}

export class CustomEvent<Detail = unknown> extends Event {
  readonly detail: Detail | null
  constructor(type: string, init?: EventInit & { detail?: Detail }) {
    super(type, init)
    this.detail = init?.detail ?? null
  }
}

export type UIEventInit = EventInit & { detail?: number; view?: unknown }

export class UIEvent extends Event {
  detail: number
  view: unknown
  constructor(type: string, init?: UIEventInit) {
    super(type, init)
    this.detail = init?.detail ?? 0
    this.view = init?.view ?? null
  }
}

export type ModifierInit = {
  ctrlKey?: boolean
  shiftKey?: boolean
  altKey?: boolean
  metaKey?: boolean
}

export type MouseEventInit = UIEventInit &
  ModifierInit & {
    screenX?: number
    screenY?: number
    clientX?: number
    clientY?: number
    movementX?: number
    movementY?: number
    button?: number
    buttons?: number
    relatedTarget?: object | null
  }

export class MouseEvent extends UIEvent {
  screenX: number
  screenY: number
  clientX: number
  clientY: number
  movementX: number
  movementY: number
  button: number
  buttons: number
  ctrlKey: boolean
  shiftKey: boolean
  altKey: boolean
  metaKey: boolean
  relatedTarget: object | null
  // the target's position, which needs its layout; set when the event is dispatched
  offsetX = 0
  offsetY = 0
  constructor(type: string, init?: MouseEventInit) {
    super(type, init)
    this.screenX = init?.screenX ?? 0
    this.screenY = init?.screenY ?? 0
    this.clientX = init?.clientX ?? 0
    this.clientY = init?.clientY ?? 0
    this.movementX = init?.movementX ?? 0
    this.movementY = init?.movementY ?? 0
    this.button = init?.button ?? 0
    this.buttons = init?.buttons ?? 0
    this.ctrlKey = !!init?.ctrlKey
    this.shiftKey = !!init?.shiftKey
    this.altKey = !!init?.altKey
    this.metaKey = !!init?.metaKey
    this.relatedTarget = init?.relatedTarget ?? null
  }
  get x() {
    return this.clientX
  }
  get y() {
    return this.clientY
  }
  get pageX() {
    return this.clientX
  }
  get pageY() {
    return this.clientY
  }
  getModifierState(key: string) {
    return modifier(this, key)
  }
}

function modifier(event: Required<ModifierInit>, key: string) {
  return (
    (key === 'Shift' && event.shiftKey) ||
    (key === 'Control' && event.ctrlKey) ||
    (key === 'Alt' && event.altKey) ||
    (key === 'Meta' && event.metaKey)
  )
}

export type PointerEventInit = MouseEventInit & {
  pointerId?: number
  width?: number
  height?: number
  pressure?: number
  tangentialPressure?: number
  tiltX?: number
  tiltY?: number
  twist?: number
  pointerType?: string
  isPrimary?: boolean
}

export class PointerEvent extends MouseEvent {
  pointerId: number
  width: number
  height: number
  pressure: number
  tangentialPressure: number
  tiltX: number
  tiltY: number
  twist: number
  pointerType: string
  isPrimary: boolean
  constructor(type: string, init?: PointerEventInit) {
    super(type, init)
    this.pointerId = init?.pointerId ?? 0
    this.width = init?.width ?? 1
    this.height = init?.height ?? 1
    this.pressure = init?.pressure ?? 0
    this.tangentialPressure = init?.tangentialPressure ?? 0
    this.tiltX = init?.tiltX ?? 0
    this.tiltY = init?.tiltY ?? 0
    this.twist = init?.twist ?? 0
    this.pointerType = init?.pointerType ?? ''
    this.isPrimary = !!init?.isPrimary
  }
  getCoalescedEvents(): PointerEvent[] {
    return this.isTrusted && this.type === 'pointermove' ? [this] : []
  }
  getPredictedEvents(): PointerEvent[] {
    return []
  }
}

export class WheelEvent extends MouseEvent {
  static readonly DOM_DELTA_PIXEL = 0
  static readonly DOM_DELTA_LINE = 1
  static readonly DOM_DELTA_PAGE = 2
  deltaX: number
  deltaY: number
  deltaZ: number
  deltaMode: number
  constructor(
    type: string,
    init?: MouseEventInit & {
      deltaX?: number
      deltaY?: number
      deltaZ?: number
      deltaMode?: number
    },
  ) {
    super(type, init)
    this.deltaX = init?.deltaX ?? 0
    this.deltaY = init?.deltaY ?? 0
    this.deltaZ = init?.deltaZ ?? 0
    this.deltaMode = init?.deltaMode ?? 0
  }
}

export type TouchInit = {
  identifier: number
  target: object
  clientX?: number
  clientY?: number
  screenX?: number
  screenY?: number
  pageX?: number
  pageY?: number
  radiusX?: number
  radiusY?: number
  rotationAngle?: number
  force?: number
}

export class Touch {
  readonly identifier: number
  readonly target: object
  readonly clientX: number
  readonly clientY: number
  readonly screenX: number
  readonly screenY: number
  readonly pageX: number
  readonly pageY: number
  readonly radiusX: number
  readonly radiusY: number
  readonly rotationAngle: number
  readonly force: number
  constructor(init: TouchInit) {
    this.identifier = init.identifier
    this.target = init.target
    this.clientX = init.clientX ?? 0
    this.clientY = init.clientY ?? 0
    this.screenX = init.screenX ?? 0
    this.screenY = init.screenY ?? 0
    this.pageX = init.pageX ?? this.clientX
    this.pageY = init.pageY ?? this.clientY
    this.radiusX = init.radiusX ?? 0
    this.radiusY = init.radiusY ?? 0
    this.rotationAngle = init.rotationAngle ?? 0
    this.force = init.force ?? 0
  }
}

// a TouchList: indexable, with item() and length
export type TouchList = Touch[] & { item(index: number): Touch | null }
const touchList = (touches: readonly Touch[] = []): TouchList =>
  Object.assign([...touches], {
    item(this: Touch[], index: number) {
      return this[index] ?? null
    },
  })

export class TouchEvent extends UIEvent {
  touches: TouchList
  targetTouches: TouchList
  changedTouches: TouchList
  ctrlKey: boolean
  shiftKey: boolean
  altKey: boolean
  metaKey: boolean
  constructor(
    type: string,
    init?: UIEventInit &
      ModifierInit & {
        touches?: readonly Touch[]
        targetTouches?: readonly Touch[]
        changedTouches?: readonly Touch[]
      },
  ) {
    super(type, init)
    this.touches = touchList(init?.touches)
    this.targetTouches = touchList(init?.targetTouches)
    this.changedTouches = touchList(init?.changedTouches)
    this.ctrlKey = !!init?.ctrlKey
    this.shiftKey = !!init?.shiftKey
    this.altKey = !!init?.altKey
    this.metaKey = !!init?.metaKey
  }
  getModifierState(key: string) {
    return modifier(this, key)
  }
}

export class InputEvent extends UIEvent {
  data: string | null
  inputType: string
  isComposing: boolean
  dataTransfer = null
  constructor(
    type: string,
    init?: UIEventInit & {
      data?: string | null
      inputType?: string
      isComposing?: boolean
    },
  ) {
    super(type, init)
    this.data = init?.data ?? null
    this.inputType = init?.inputType ?? ''
    this.isComposing = !!init?.isComposing
  }
  getTargetRanges() {
    return []
  }
}

export class ClipboardEvent extends Event {
  clipboardData: NativeClipboardData | null
  constructor(
    type: string,
    init?: EventInit & { clipboardData?: NativeClipboardData | null },
  ) {
    super(type, init)
    this.clipboardData = init?.clipboardData ?? null
  }
}

export class FocusEvent extends UIEvent {
  relatedTarget: object | null
  constructor(type: string, init?: UIEventInit & { relatedTarget?: object | null }) {
    super(type, init)
    this.relatedTarget = init?.relatedTarget ?? null
  }
}

export class CompositionEvent extends UIEvent {
  readonly data: string

  constructor(type: string, init?: UIEventInit & { data?: string }) {
    super(type, init)
    this.data = init?.data ?? ''
  }
}

export class KeyboardEvent extends UIEvent {
  static readonly DOM_KEY_LOCATION_STANDARD = 0
  key: string
  code: string
  location: number
  repeat: boolean
  isComposing: boolean
  ctrlKey: boolean
  shiftKey: boolean
  altKey: boolean
  metaKey: boolean
  constructor(
    type: string,
    init?: UIEventInit &
      ModifierInit & {
        key?: string
        code?: string
        location?: number
        repeat?: boolean
        isComposing?: boolean
      },
  ) {
    super(type, init)
    this.key = init?.key ?? ''
    this.code = init?.code ?? ''
    this.location = init?.location ?? 0
    this.repeat = !!init?.repeat
    this.isComposing = !!init?.isComposing
    this.ctrlKey = !!init?.ctrlKey
    this.shiftKey = !!init?.shiftKey
    this.altKey = !!init?.altKey
    this.metaKey = !!init?.metaKey
  }
  getModifierState(key: string) {
    return modifier(this, key)
  }
}

export class SubmitEvent extends Event {
  submitter: object | null
  constructor(type: string, init?: EventInit & { submitter?: object | null }) {
    super(type, init)
    this.submitter = init?.submitter ?? null
  }
}

export class ToggleEvent extends Event {
  oldState: string
  newState: string
  constructor(type: string, init?: EventInit & { oldState?: string; newState?: string }) {
    super(type, init)
    this.oldState = init?.oldState ?? ''
    this.newState = init?.newState ?? ''
  }
}

export class AnimationEvent extends Event {
  readonly animationName: string
  readonly elapsedTime: number
  readonly pseudoElement: string
  constructor(type: string, init?: AnimationEventInit) {
    super(type, init)
    this.animationName = init?.animationName ?? ''
    this.elapsedTime = init?.elapsedTime ?? 0
    this.pseudoElement = init?.pseudoElement ?? ''
  }
}

export class TransitionEvent extends Event {
  readonly propertyName: string
  readonly elapsedTime: number
  readonly pseudoElement: string
  constructor(type: string, init?: TransitionEventInit) {
    super(type, init)
    this.propertyName = init?.propertyName ?? ''
    this.elapsedTime = init?.elapsedTime ?? 0
    this.pseudoElement = init?.pseudoElement ?? ''
  }
}

export const EVENT_CLASSES = {
  Event,
  CustomEvent,
  ErrorEvent,
  PromiseRejectionEvent,
  UIEvent,
  MouseEvent,
  PointerEvent,
  WheelEvent,
  Touch,
  TouchEvent,
  InputEvent,
  ClipboardEvent,
  CompositionEvent,
  FocusEvent,
  KeyboardEvent,
  SubmitEvent,
  ToggleEvent,
  AnimationEvent,
  TransitionEvent,
}

// the window installs these as its globals, so an app's `new Event()` is the
// class this client dispatches
export function installEventGlobals(scope: object) {
  Object.assign(scope, EVENT_CLASSES, {
    reportError(error: unknown) {
      if (!dispatchUncaught(error)) console.error(error)
    },
    // the native hosts report uncaught errors and rejections through these before they log
    __oneReportError: dispatchUncaught,
    __oneReportRejection: dispatchUnhandledRejection,
  })
}

let reporting = false
// what JavaScript leaves uncaught reaches the window as in a browser, where a listener that
// cancels the event keeps it out of the log; true when one did. an error an error listener
// throws is only logged, as a browser does not report it again
export function dispatchUncaught(error: unknown) {
  if (reporting) return false
  reporting = true
  try {
    const message = error instanceof Error ? error.message : String(error)
    const event = new ErrorEvent('error', { error, message, cancelable: true })
    event.isTrusted = true
    return !dispatchOuter(event, globalThis)
  } finally {
    reporting = false
  }
}

export function dispatchUnhandledRejection(promise: Promise<unknown>, reason: unknown) {
  const event = new PromiseRejectionEvent('unhandledrejection', {
    promise,
    reason,
    cancelable: true,
  })
  event.isTrusted = true
  return !dispatchOuter(event, globalThis)
}

// React's prop for a native event type: the capture variant adds Capture.
// `target` types are ones React listens for on the element itself, so their
// bubble handler runs at the target only.
export const REACT_PROPS: Record<
  string,
  { bubble: string; capture: string; target: boolean }
> = {}
export const REACT_PROP_TYPES = new Map<string, string>()
for (const [types, target] of [
  [
    'click:Click dblclick:DoubleClick contextmenu:ContextMenu auxclick:AuxClick ' +
      'pointerdown:PointerDown pointermove:PointerMove pointerup:PointerUp ' +
      'pointercancel:PointerCancel pointerover:PointerOver pointerout:PointerOut ' +
      'gotpointercapture:GotPointerCapture lostpointercapture:LostPointerCapture ' +
      'mousedown:MouseDown mouseup:MouseUp mousemove:MouseMove mouseover:MouseOver ' +
      'mouseout:MouseOut touchstart:TouchStart touchmove:TouchMove touchend:TouchEnd ' +
      'touchcancel:TouchCancel wheel:Wheel input:Input change:Change ' +
      'compositionstart:CompositionStart compositionupdate:CompositionUpdate compositionend:CompositionEnd ' +
      'beforeinput:BeforeInput paste:Paste select:Select submit:Submit reset:Reset invalid:Invalid ' +
      'keydown:KeyDown keyup:KeyUp keypress:KeyPress focusin:Focus focusout:Blur ' +
      'animationstart:AnimationStart animationiteration:AnimationIteration animationend:AnimationEnd ' +
      'transitionrun:TransitionRun transitionstart:TransitionStart transitionend:TransitionEnd transitioncancel:TransitionCancel',
    false,
  ],
  [
    'scroll:Scroll scrollend:ScrollEnd toggle:Toggle beforetoggle:BeforeToggle ' +
      'close:Close cancel:Cancel load:Load error:Error loadstart:LoadStart durationchange:DurationChange loadedmetadata:LoadedMetadata ' +
      'loadeddata:LoadedData canplay:CanPlay canplaythrough:CanPlayThrough play:Play ' +
      'playing:Playing pause:Pause timeupdate:TimeUpdate seeking:Seeking seeked:Seeked ' +
      'volumechange:VolumeChange ended:Ended resize:Resize pointerenter:PointerEnter ' +
      'pointerleave:PointerLeave mouseenter:MouseEnter mouseleave:MouseLeave',
    true,
  ],
] as const)
  for (const pair of types.split(' ')) {
    const [type, name] = pair.split(':')
    REACT_PROPS[type!] = { bubble: `on${name}`, capture: `on${name}Capture`, target }
    REACT_PROP_TYPES.set(`on${name}`, type!).set(`on${name}Capture`, type!)
  }

// React listens for these passively on its root, so its handlers cannot
// prevent their default
const REACT_PASSIVE = new Set(['touchstart', 'touchmove', 'wheel'])

type ReactHandler<E> = ((event: E) => void) | undefined
// the React prop handler for a node; `props` is the node's DOM props
export type ReactHandlerOf<E, Props extends object = object> = (
  props: Props,
  capture: boolean,
) => ReactHandler<E>

function propHandler<E>(props: object, name: string): ReactHandler<E> {
  const value: unknown = Reflect.get(props, name)
  return typeof value === 'function'
    ? (event: E) => {
        Reflect.apply(value, undefined, [event])
      }
    : undefined
}

export function reactHandler<E extends Event, Props extends object = object>(
  type: string,
): ReactHandlerOf<E, Props> | undefined {
  const entry = REACT_PROPS[type]
  if (!entry) return
  return (props, capture) => propHandler(props, capture ? entry.capture : entry.bubble)
}

// window and document, inner first; set by whoever installs them
let outerTargets: () => readonly object[] = () => []
export function setOuterTargets(get: () => readonly object[]) {
  outerTargets = get
}

// clients that tell the core which keys reach a listener watch window and document
const outerWatchers = new Set<() => void>()
export function watchOuterListeners(watch: () => void) {
  outerWatchers.add(watch)
  return () => void outerWatchers.delete(watch)
}
export function outerListenersChanged() {
  for (const watch of outerWatchers) watch()
}
export function outerListensFor(types: ReadonlySet<string>) {
  return outerTargets().some((target) => listensFor(target, types))
}
export function outerTargetList() {
  return outerTargets()
}
// the bits, by `index`, of the types window and document listeners hear
export function outerListenerMasks(index: ReadonlyMap<string, number>) {
  let capture = 0,
    bubble = 0
  for (const target of outerTargets()) {
    const masks = listenerMasks(target, index)
    capture |= masks.capture
    bubble |= masks.bubble
  }
  return { capture, bubble }
}

// the window, which React names as the other side of an enter or leave
// to or from outside
export function outermostTarget() {
  return outerTargets().at(-1) ?? null
}

function invokeListeners(event: Event, at: object, phase: 'capture' | 'bubble' | 'both') {
  const list = listeners.get(at)
  if (!list?.length) return
  // listeners added during dispatch on this target do not run
  for (const listener of list.slice()) {
    if (event.immediatePropagationStopped) return
    if (listener.removed || listener.type !== event.type) continue
    if (phase === 'capture' ? !listener.capture : phase === 'bubble' && listener.capture)
      continue
    if (listener.once) removeListener(at, listener)
    event.inPassiveListener = listener.passive
    try {
      const callback = listener.callback
      if (typeof callback === 'function') callback.call(at, event)
      else callback.handleEvent(event)
    } catch (error) {
      reportError(error)
    } finally {
      event.inPassiveListener = false
    }
  }
}

function reportError(error: unknown) {
  if (typeof globalThis.reportError === 'function') globalThis.reportError(error)
  else console.error(error)
}

export function elementPath<Node extends DOMPathNode>(
  target: Node,
  isNode: (value: unknown) => value is Node,
) {
  const path: Node[] = []
  for (let node: unknown = target; isNode(node); node = node.parent)
    if (node.dom && node.dom.tag !== '#text') path.push(node)
  return path
}

// runs `event` at `target` through its element ancestors, window and document:
// listeners and the React handler `react` gives for each node. returns the
// element path, target first.
export function dispatchPath<Node extends DOMPathNode, E extends Event>(
  event: E,
  target: Node,
  isNode: (value: unknown) => value is Node,
  // null runs listeners only
  react: ReactHandlerOf<E, NonNullable<Node['dom']>['props']> | null = reactHandler(
    event.type,
  ) ?? null,
  // what React dispatches from the same event after its bubbling handlers,
  // such as a checkbox's onChange from its click
  reactAfter?: (path: readonly Node[]) => void,
) {
  const path = elementPath(target, isNode)
  const outer = outerTargets()
  event.target = target
  event.path = [...path, ...outer]
  const set = (at: object, phase: number) => {
    event.currentTarget = at
    event.eventPhase = phase
  }
  const stopped = () => event.propagationStopped
  const reactTargetOnly = !!REACT_PROPS[event.type]?.target
  const runReact = (node: Node, capture: boolean) => {
    event.inPassiveListener = REACT_PASSIVE.has(event.type)
    react?.(node.dom!.props, capture)?.(event)
    event.inPassiveListener = false
  }
  try {
    for (let index = outer.length - 1; index >= 0 && !stopped(); index--) {
      set(outer[index]!, PHASE.capturing)
      invokeListeners(event, outer[index]!, 'capture')
    }
    // React runs its handlers from listeners on its root, so they see the
    // capturing and bubbling phases, the target included
    if (react)
      for (let index = path.length - 1; index >= 0 && !stopped(); index--) {
        set(path[index]!, PHASE.capturing)
        runReact(path[index]!, true)
      }
    for (let index = path.length - 1; index > 0 && !stopped(); index--) {
      set(path[index]!, PHASE.capturing)
      invokeListeners(event, path[index]!, 'capture')
    }
    if (!stopped() && path.length) {
      set(path[0]!, PHASE.atTarget)
      if (react && reactTargetOnly) runReact(path[0]!, false)
      invokeListeners(event, path[0]!, 'capture')
      if (!stopped()) invokeListeners(event, path[0]!, 'bubble')
    }
    if (event.bubbles)
      for (let index = 1; index < path.length && !stopped(); index++) {
        set(path[index]!, PHASE.bubbling)
        invokeListeners(event, path[index]!, 'bubble')
      }
    if (react && !reactTargetOnly)
      for (let index = 0; index < path.length && !stopped(); index++) {
        set(path[index]!, PHASE.bubbling)
        runReact(path[index]!, false)
      }
    reactAfter?.(path)
    if (event.bubbles)
      for (let index = 0; index < outer.length && !stopped(); index++) {
        set(outer[index]!, PHASE.bubbling)
        invokeListeners(event, outer[index]!, 'bubble')
      }
  } finally {
    event.currentTarget = null
    event.eventPhase = PHASE.none
    event.propagationStopped = false
    event.immediatePropagationStopped = false
  }
  return path
}

// the bits, by `index`, of the types the target's own listeners hear while
// capturing and while bubbling
export function listenerMasks(target: object, index: ReadonlyMap<string, number>) {
  let capture = 0,
    bubble = 0
  for (const listener of listeners.get(target) ?? []) {
    const at = index.get(listener.type)
    if (at === undefined) continue
    if (listener.capture) capture |= 1 << at
    else bubble |= 1 << at
  }
  return { capture, bubble }
}

// runs `event` at `target` through the handler steps the core routed: `node`
// and `step` read each one. returns whether anything ran.
export function dispatchRoute<Node extends DOMPathNode, E extends Event>(
  event: E,
  target: Node,
  count: number,
  node: (index: number) => Node | undefined,
  step: (index: number) => number,
  path: () => readonly object[],
  react: ReactHandlerOf<E, NonNullable<Node['dom']>['props']> | null,
  reactAfter?: () => void,
) {
  event.target = target
  event.path = path
  const outer = outerTargets()
  const passive = REACT_PASSIVE.has(event.type)
  let after = reactAfter
  const set = (at: object, phase: number) => {
    event.currentTarget = at
    event.eventPhase = phase
  }
  const runReact = (at: Node, capture: boolean) => {
    const props = at.dom?.props
    if (!props) return
    event.inPassiveListener = passive
    react?.(props, capture)?.(event)
    event.inPassiveListener = false
  }
  try {
    for (let index = 0; index < count; index++) {
      const kind = step(index)
      if (kind === DomStep.outerBubble && after) {
        after()
        after = undefined
      }
      if (event.propagationStopped) continue
      if (kind === DomStep.outerCapture) {
        for (let at = outer.length - 1; at >= 0 && !event.propagationStopped; at--) {
          set(outer[at]!, PHASE.capturing)
          invokeListeners(event, outer[at]!, 'capture')
        }
        continue
      }
      if (kind === DomStep.outerBubble) {
        for (let at = 0; at < outer.length && !event.propagationStopped; at++) {
          set(outer[at]!, PHASE.bubbling)
          invokeListeners(event, outer[at]!, 'bubble')
        }
        continue
      }
      const at = node(index)
      if (!at) continue
      switch (kind) {
        case DomStep.reactCapture:
          set(at, PHASE.capturing)
          runReact(at, true)
          break
        case DomStep.capture:
          set(at, PHASE.capturing)
          invokeListeners(event, at, 'capture')
          break
        case DomStep.reactTarget:
          set(at, PHASE.atTarget)
          runReact(at, false)
          break
        case DomStep.targetCapture:
          set(at, PHASE.atTarget)
          invokeListeners(event, at, 'capture')
          break
        case DomStep.targetBubble:
          set(at, PHASE.atTarget)
          invokeListeners(event, at, 'bubble')
          break
        case DomStep.bubble:
          set(at, PHASE.bubbling)
          invokeListeners(event, at, 'bubble')
          break
        case DomStep.reactBubble:
          set(at, PHASE.bubbling)
          runReact(at, false)
          break
      }
    }
    after?.()
  } finally {
    event.currentTarget = null
    event.eventPhase = PHASE.none
    event.propagationStopped = false
    event.immediatePropagationStopped = false
  }
  return count > 0
}

// an event React makes itself and sends through its capture and bubble
// handlers only, as onChange for a checkbox's click
export function dispatchReactPhases<Node extends DOMPathNode>(
  event: Event,
  path: readonly Node[],
) {
  const react = reactHandler(event.type)
  if (!react || !path.length) return
  event.target = path[0]!
  try {
    for (let index = path.length - 1; index >= 0 && !event.propagationStopped; index--) {
      event.currentTarget = path[index]!
      event.eventPhase = PHASE.capturing
      react(path[index]!.dom!.props, true)?.(event)
    }
    for (let index = 0; index < path.length && !event.propagationStopped; index++) {
      event.currentTarget = path[index]!
      event.eventPhase = PHASE.bubbling
      react(path[index]!.dom!.props, false)?.(event)
    }
  } finally {
    event.currentTarget = null
    event.eventPhase = PHASE.none
  }
}

// React's enter and leave, which it makes itself from over and out: the
// handlers on `nodes`, in order, see the event at `target` while bubbling
export function dispatchReact<Node extends DOMPathNode>(
  event: Event,
  target: Node,
  nodes: readonly Node[],
) {
  const react = reactHandler(event.type)
  if (!react) return
  event.target = target
  try {
    for (const node of nodes) {
      if (event.propagationStopped || !node.dom) break
      event.currentTarget = node
      event.eventPhase = PHASE.bubbling
      react(node.dom.props, false)?.(event)
    }
  } finally {
    event.currentTarget = null
    event.eventPhase = PHASE.none
  }
}

// an event at a target outside the element tree, such as window or document
export function dispatchOuter(event: Event, target: object) {
  const outer = outerTargets()
  const at = outer.indexOf(target)
  const path = at < 0 ? [target] : outer.slice(at)
  event.target = target
  event.path = path
  try {
    for (let index = path.length - 1; index > 0 && !event.propagationStopped; index--) {
      event.currentTarget = path[index]!
      event.eventPhase = PHASE.capturing
      invokeListeners(event, path[index]!, 'capture')
    }
    if (!event.propagationStopped) {
      event.currentTarget = target
      event.eventPhase = PHASE.atTarget
      invokeListeners(event, target, 'both')
    }
    if (event.bubbles)
      for (let index = 1; index < path.length && !event.propagationStopped; index++) {
        event.currentTarget = path[index]!
        event.eventPhase = PHASE.bubbling
        invokeListeners(event, path[index]!, 'bubble')
      }
  } finally {
    event.currentTarget = null
    event.eventPhase = PHASE.none
    event.propagationStopped = false
    event.immediatePropagationStopped = false
  }
  return !event.defaultPrevented
}
