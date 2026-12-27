// peach_core.h for TypeScript clients: the same calls, statuses, handles and
// style records, so an app written against PeachCore runs on any tier of the
// light web. a failing call throws PeachError with
// the status the C call returns.

import {
  gestureEventType,
  type GestureState,
} from '../../../one-v3/src/platform/gesture/codes'
import { codeOf, PeachError, PeachStatus } from '../globals/core-status'
import type {
  PeachGestureEvent,
  PeachRecognizer,
  PointerPhase,
  RecognizerDesc,
} from '../../../one-v3/src/platform/gesture/gestureContract'
import type { DOMProgressSpec } from '../core/web/dom-progress'
import type { Kernel } from '../kernel/kernel'
import type {
  PeachDevice,
  Personality as DevicePersonality,
  StyleViewport,
} from '../native/deviceContract'
import type { Commit } from './commit'
import type { DOMInputSpec, DOMTextInputSpec, InputType } from './dom-input'
import type { ViewTransitionStage } from './dom-view-transition'

export * from '../globals/core-status'
export * from '../../../one-v3/src/platform/gesture/codes'
export type { PeachDevice, StyleViewport } from '../native/deviceContract'
export { PointerPhase } from '../../../one-v3/src/platform/gesture/gestureContract'
export type {
  FlingConfig,
  HitSlop,
  LongPressConfig,
  PanConfig,
  PeachGestureEvent,
  PeachRecognizer,
  RecognizerDesc,
  RecognizerGroup,
  TapConfig,
} from '../../../one-v3/src/platform/gesture/gestureContract'

export const NodeKind = {
  box: 0,
  text: 1,
  image: 2,
  scroll: 3,
  leaf: 4,
  vector: 5,
} as const
export type NodeKind = (typeof NodeKind)[keyof typeof NodeKind]

export const Personality = { none: 0, ios: 1, android: 2 } as const satisfies Record<
  string,
  DevicePersonality
>
export type Personality = DevicePersonality

export const HoverPhase = { move: 0, exit: 1 } as const
export type HoverPhase = (typeof HoverPhase)[keyof typeof HoverPhase]
export type PeachPointerPoint = {
  pointer: number
  x: number
  y: number
  stationary?: boolean
}

export const EventType = {
  touch: 0,
  frameChanged: 1,
  scroll: 2,
  resourceFailed: 3,
  resourceLoaded: 4,
  gesture: gestureEventType,
  listRange: 6,
  textFailed: 7,
  accessibilityActionInvoked: 8,
  control: 10,
  menuContact: 12,
  appState: 13,
  intersection: 14,
  wheel: 15,
  textSelect: 16,
  animationFinish: 18,
  textLink: 20,
  listProjection: 21,
  contextMenu: 22,
  valuesChanged: 23,
  cssMotion: 24,
  controlStyle: 25,
} as const
export type EventType = (typeof EventType)[keyof typeof EventType]

// peach_txn_observe bits
export const Observe = {
  frame: 1,
  touch: 2,
  scroll: 4,
  touchSlop: 8,
  wheel: 16,
  wheelBlocking: 32,
} as const

export const TouchPhase = {
  began: 0,
  moved: 1,
  ended: 2,
  cancelled: 3,
  scrolled: 4,
  movedInSlop: 5,
} as const
export type TouchPhase = (typeof TouchPhase)[keyof typeof TouchPhase]
// peach_app_state
export const AppState = { active: 0, inactive: 1, background: 2 } as const
export type AppState = (typeof AppState)[keyof typeof AppState]
// peach_scroll_align
export const ScrollAlign = { start: 0, center: 1, end: 2, nearest: 3 } as const
export type ScrollAlign = (typeof ScrollAlign)[keyof typeof ScrollAlign]
// peach_scroll_target: a scroll container and the offset it takes
export type PeachScrollTarget = { node: PeachNode; x: number; y: number }
// peach_resource_state
export const ResourceState = { idle: 0, loading: 1, loaded: 2, failed: 3 } as const
export type ResourceState = (typeof ResourceState)[keyof typeof ResourceState]
// peach_resource_info: the decoded size in pixels, 0 until loaded
export type PeachResourceInfo = { state: ResourceState; width: number; height: number }
export function resourceInfo(
  state: number,
  width: number,
  height: number,
): PeachResourceInfo {
  const known = codeOf(ResourceState, state)
  if (known === undefined)
    throw new PeachError(PeachStatus.host, `unknown resource state ${state}`)
  return { state: known, width, height }
}

export const ScrollPhase = {
  moved: 0,
  dragBegan: 1,
  dragEnded: 2,
  momentumBegan: 3,
  momentumEnded: 4,
  toTop: 5,
} as const
export type ScrollPhase = (typeof ScrollPhase)[keyof typeof ScrollPhase]
// who moved a scroll offset: a drag or deceleration, or the host correcting it after a layout change
export const ScrollOrigin = { programmatic: 0, user: 1, layoutCorrection: 2 } as const

export const ScrollFlag = {
  horizontal: 1,
  noBounce: 2,
  paging: 4,
  directionalLock: 8,
  noSnapToStart: 16,
  noSnapToEnd: 32,
  disableIntervalMomentum: 64,
  disabled: 128,
  nested: 256,
  contentOffset: 1024,
} as const

// slot in the low 32 bits, generation above (web/handle.ts)
export type PeachNode = number

export const enum AnimationCommand {
  read,
  pause,
  play,
  cancel,
  seek,
  rate,
  finish,
}

export type AnimationTiming = {
  duration: number
  delay: number
  iterations: number
  direction: number
  fill: number
  easing: string
}

export type AnimationState = [state: number, time: number, rate: number]

export const enum SelectorQuery {
  matches,
  closest,
  first,
  all,
}
export type PeachHostKey = {
  type: 'keydown' | 'keyup'
  key: string
  code: string
  shiftKey: boolean
  ctrlKey: boolean
  altKey: boolean
  metaKey: boolean
  repeat: boolean
  isComposing: boolean
}
// peach_core_focus.h
export const FocusOrigin = {
  script: 0,
  pointer: 1,
  keyboard: 2,
  native: 3,
  pressDefault: 4,
  pressCancel: 5,
} as const
export type FocusOrigin = (typeof FocusOrigin)[keyof typeof FocusOrigin]
export const FocusFlag = {
  focusable: 1,
  inert: 2,
  typed: 4,
  keys: 8,
  modal: 16,
  activateEnter: 32,
  activateSpace: 64,
  native: 128,
  closable: 256,
  pressKeeps: 512,
} as const
export type PeachFocusChange = { previous: PeachNode; next: PeachNode; visible: boolean }
// the app side of the core's focus owner
export type PeachFocusClient = {
  // a change the core made itself: keys, a native field, a press, a modal or fixup
  focus(change: PeachFocusChange): void
  // a key whose path has a listener; returns whether the app prevented its default
  key(target: PeachNode, key: PeachHostKey): boolean
  text(target: PeachNode, before: boolean, kind: number, data: string | null): boolean
  // Enter or Space activated target
  activate(target: PeachNode): void
  // a close request reached target, the latest open modal dialog or auto popover
  close(target: PeachNode): void
}
export type MotionScroll = { node: PeachNode; axis: 'x' | 'y' }
export type PeachSurface = number
export type PeachResource = number
export const NODE_NONE: PeachNode = 0
// the gesture events of the core's own tap and long press on an element
// (peach_core_dom_route.h)
export const DOM_TAP: PeachRecognizer = 1
export const DOM_LONG_PRESS: PeachRecognizer = 2

export type PeachRect = { x: number; y: number; width: number; height: number }

// peach_element_geometry: what the web's element geometry readers report, in points
export type PeachNodeGeometry = {
  clientRect: PeachRect
  offsetRect: PeachRect
  contentBox: PeachRect
  offsetParent: PeachNode
  clientLeft: number
  clientTop: number
  clientWidth: number
  clientHeight: number
  scrollLeft: number
  scrollTop: number
  scrollWidth: number
  scrollHeight: number
}

type EventBase = { surface: PeachSurface; node: PeachNode; timeMs: number }
// a point in the node and on the surface
type EventPoint = { x: number; y: number; surfaceX: number; surfaceY: number }

// the peach_event payload its type names; velocities are points per second
export type PeachTouchEvent = EventBase &
  EventPoint & {
    type: typeof EventType.touch
    phase: TouchPhase
    pointer: number
    focusPress?: number
  }
// wheel input at a DOM target; held names the scroll waiting on wheelResolve
export type PeachWheelEvent = EventBase & {
  type: typeof EventType.wheel
  surfaceX: number
  surfaceY: number
  deltaX: number
  deltaY: number
  held: number
  offsetX: number
  offsetY: number
}
export type PeachFrameEvent = EventBase & {
  type: typeof EventType.frameChanged
  frame: PeachRect
  size?: { width: number; height: number }
}
export type PeachScrollEvent = EventBase & {
  type: typeof EventType.scroll
  offset: { x: number; y: number }
  velocity: { x: number; y: number }
  phase: ScrollPhase
  origin: number
  followingEnd: boolean
}
export type ScrollReportHandler = (
  event: import('../../../one-v3/src/platform/scrollTypes').ScrollEvent,
) => void
export type PeachResourceEvent = EventBase & {
  type: typeof EventType.resourceLoaded | typeof EventType.resourceFailed
  resource: PeachResource
  width: number
  height: number
}
export type PeachListRangeEvent = EventBase & {
  type: typeof EventType.listRange
  first: number
  end: number
  sequence: number
  visibleFirst: number
  visibleEnd: number
}
export type PeachListProjectionEvent = EventBase & {
  type: typeof EventType.listProjection
  change: number
  run: number
  settled: boolean
}
// the host text shaper failed to measure a root Text, which lays out empty
export type PeachTextFailedEvent = EventBase & {
  type: typeof EventType.textFailed
  status: PeachStatus
}
export type PeachAccessibilityActionEvent = EventBase & {
  type: typeof EventType.accessibilityActionInvoked
  action: number
}
export type PeachAppStateEvent = EventBase & {
  type: typeof EventType.appState
  state: AppState
}
// an intersection registration's threshold index or intersecting state changed
export type PeachIntersectionEvent = EventBase & {
  type: typeof EventType.intersection
  id: number
  geometry?: PeachIntersection
}
type PeachCssAnimationFinishedEvent = EventBase & {
  type: typeof EventType.animationFinish
  id: number
}
// an animation or transition event: a MOTION_TYPES index, the animation's or
// property's name and seconds of play
export type PeachCssMotionEvent = EventBase & {
  type: typeof EventType.cssMotion
  kind: number
  name: string
  elapsed: number
}
type PeachResizeEvent = EventBase & {
  type: typeof import('../core/web/dom-observers').resizeEventType
}
// peach_intersection: client rects on the surface
export type PeachIntersection = {
  bounds: PeachRect
  intersection: PeachRect
  root: PeachRect
  ratio: number
  intersecting: boolean
}
export type PeachControlEvent = EventBase & {
  type: typeof EventType.control
  kind: number
  phase: number
  flags: number
  report: number
  values: number[]
  textBytes?: number[]
}
export type PeachEvent =
  | PeachResizeEvent
  | PeachTouchEvent
  | PeachWheelEvent
  | PeachFrameEvent
  | PeachScrollEvent
  | PeachResourceEvent
  | PeachGestureEvent
  | PeachListRangeEvent
  | PeachListProjectionEvent
  | PeachTextFailedEvent
  | PeachAccessibilityActionEvent
  | PeachControlEvent
  | PeachAppStateEvent
  | PeachIntersectionEvent
  | PeachCssAnimationFinishedEvent
  | PeachCssMotionEvent
  | (EventBase & { type: typeof EventType.textSelect })
  | (EventBase & { type: typeof EventType.textLink })
  | (EventBase & { type: typeof EventType.controlStyle })
  | (EventBase & {
      type: typeof EventType.contextMenu
      surfaceX: number
      surfaceY: number
    })

export type ScrollProps = {
  flags: number
  alwaysBounce: 0 | 1 | 2
  deceleration: 0 | 1 | 2 | 3
  decelerationRate: number
  snapInterval: number
  snapAlignment: 0 | 1 | 2
  snapOffsets: readonly number[]
  contentOffset?: { x: number; y: number }
  adjustedInset?: { top: number; left: number; bottom: number; right: number }
  refreshBaseTopInset: number
  refreshProgressViewOffset: number
}

export const NestedScrollPhase = {
  start: 0,
  accepted: 1,
  preScroll: 2,
  scroll: 3,
  stop: 4,
  preFling: 5,
  fling: 6,
} as const
export type NestedScrollPhase = (typeof NestedScrollPhase)[keyof typeof NestedScrollPhase]
export const NestedScrollInput = { touch: 0, nonTouch: 1 } as const
export type NestedScrollInput = (typeof NestedScrollInput)[keyof typeof NestedScrollInput]
export type NestedScrollRequest = {
  target: PeachNode
  phase: Exclude<NestedScrollPhase, typeof NestedScrollPhase.accepted>
  inputType?: NestedScrollInput
  axes?: number
  deltaX?: number
  deltaY?: number
  consumedX?: number
  consumedY?: number
  flingConsumed?: boolean
}
export type NestedScrollEvent = Required<Omit<NestedScrollRequest, 'phase'>> & {
  phase: NestedScrollPhase
  parent: PeachNode
  child: PeachNode
}
export type NestedScrollResult = {
  handled: boolean
  consumedX: number
  consumedY: number
  offsetX: number
  offsetY: number
}
export type NestedScrollHandler = (
  event: NestedScrollEvent,
) => Pick<NestedScrollResult, 'handled' | 'consumedX' | 'consumedY'> | void
export type ListProps = {
  followEnd?: boolean
  followThreshold?: { value: number; relative: boolean }
  keys: readonly bigint[] | Uint32Array
  estimate: number
  lead: number
  motion?: readonly { source?: readonly number[]; observe?: boolean }[]
}
// peach_paragraph_props (peach_core_text.h) without the fields the root Text's
// style carries: textAlign, writingDirection and textAlignVertical
export const Ellipsize = { tail: 0, head: 1, middle: 2, clip: 3 } as const
export type Ellipsize = (typeof Ellipsize)[keyof typeof Ellipsize]
export const TextMetrics = {
  default: 0,
  fabric: 1,
  paper: 2,
  uikit: 3,
  swiftui: 4,
  android: 5,
} as const
export type TextMetrics = (typeof TextMetrics)[keyof typeof TextMetrics]
export type ParagraphProps = {
  numberOfLines: number
  ellipsizeMode: Ellipsize
  adjustsFontSizeToFit: boolean
  minimumFontScale: number
  includeFontPadding: boolean
  metrics: TextMetrics
  selectable?: boolean
}
// pass this record to remove an authored paragraph override.
export const DEFAULT_PARAGRAPH: ParagraphProps = {
  numberOfLines: 0,
  ellipsizeMode: Ellipsize.tail,
  adjustsFontSizeToFit: false,
  minimumFontScale: 0,
  includeFontPadding: true,
  metrics: TextMetrics.default,
  selectable: false,
}

export type PolylineProps = {
  color: readonly [number, number, number, number]
  width: number
  cap: 0 | 1 | 2
  join: 0 | 1 | 2
  miterLimit: number
  trimStart: number
  trimEnd: number
  points: readonly { x: number; y: number }[]
}

export type AccessibilityProps = {
  flags?: number
  role?: number
  semanticRole?: string
  htmlLabel?: AccessibilityToken<'htmlLabel'>
  labelFor?: string
  container?: number
  label?: string
  hint?: string
  value?: string
  identifier?: string
  language?: string
  largeContentTitle?: string
  nativeID?: string
  order?: readonly string[]
  range?: readonly [min: number, max: number, now: number]
  actions?: readonly { name: string; label?: string }[]
  pressed?: AccessibilityToken<'pressed'>
  current?: AccessibilityToken<'current'>
  hasPopup?: AccessibilityToken<'hasPopup'>
  orientation?: AccessibilityToken<'orientation'>
  required?: boolean
  invalid?: boolean
  disabled?: boolean
  selected?: boolean
  readOnly?: boolean
  multiselectable?: boolean
  atomic?: boolean
  busy?: boolean
  liveOff?: boolean
  relevant?: number
  level?: number
  setSize?: number
  positionInSet?: number
  labelledBy?: readonly string[]
  describedBy?: readonly string[]
  controls?: readonly string[]
  activeDescendant?: readonly string[]
  owns?: readonly string[]
  errorMessage?: readonly string[]
}
export const AccessibilityRelations = [
  'labelledBy',
  'describedBy',
  'controls',
  'activeDescendant',
  'owns',
  'errorMessage',
] as const
export type AccessibilityRelation = (typeof AccessibilityRelations)[number]
export type AccessibilityDetails = {
  name: string
  description: string
  liveText?: string
  relations: Partial<Record<AccessibilityRelation, PeachNode[]>>
}
// the record's aria state codes (peach_core_accessibility.h); 0 is unset
export const AccessibilityTokens = {
  pressed: ['', 'false', 'true', 'mixed'],
  current: ['', 'true', 'page', 'step', 'location', 'date', 'time', 'false'],
  hasPopup: ['', 'menu', 'listbox', 'tree', 'grid', 'dialog', 'false'],
  orientation: ['', 'horizontal', 'vertical'],
  htmlLabel: ['', 'label', 'legend', 'fieldset', 'control'],
} as const
export type AccessibilityToken<State extends keyof typeof AccessibilityTokens> = Exclude<
  (typeof AccessibilityTokens)[State][number],
  ''
>
export const AccessibilityFlag = {
  element: 1,
  hidden: 2,
  disabled: 4,
  selected: 8,
  checked: 16,
  mixed: 32,
  busy: 64,
  modal: 128,
  group: 256,
  excluded: 512,
  activate: 1024,
  escape: 2048,
  magicTap: 4096,
  adjust: 8192,
  unchecked: 16384,
  expanded: 32768,
  collapsed: 65536,
  ignoresInvertColors: 131072,
  showsLargeContentViewer: 262144,
  noUserInteraction: 524288,
  livePolite: 1048576,
  liveAssertive: 2097152,
} as const

// the record's container field (peach_txn_set_accessibility)
export const AccessibilityContainer = {
  none: 0,
  list: 1,
  dataTable: 2,
  landmark: 3,
  semanticGroup: 4,
} as const

export const AccessibilityRole = {
  button: 1,
  link: 2,
  image: 3,
  text: 4,
  header: 5,
  search: 6,
  adjustable: 7,
  switch: 8,
  keyboardKey: 9,
  tab: 10,
  summary: 11,
  checkbox: 12,
  radio: 13,
  imageButton: 14,
  tabBar: 15,
  progressBar: 16,
} as const

export const AccessibilityAction = {
  activate: 0xffffffff,
  escape: 0xfffffffe,
  magicTap: 0xfffffffd,
  increment: 0xfffffffc,
  decrement: 0xfffffffb,
} as const
export interface PeachTxn {
  create(kind: NodeKind): PeachNode
  // before = NODE_NONE appends
  insert(parent: PeachNode, child: PeachNode, before: PeachNode): void
  remove(child: PeachNode): void
  release(node: PeachNode): void
  // a style record: STYLE_ENTRY_BYTES per entry (styleRecord in ./client)
  setStyle(node: PeachNode, record: Uint8Array, replace?: boolean): void
  setCssElement?(node: PeachNode, record: Uint8Array): void
  setCssSheet?(op: number, id: number, position: number, record: Uint8Array): void
  setVector(node: PeachNode, record: Uint8Array): void
  setText(node: PeachNode, text: string): void
  setAccessibility(node: PeachNode, record: Uint8Array): void
  setPolyline(node: PeachNode, line: PolylineProps | null): void
  setImage(node: PeachNode, resource: PeachResource): void
  setScroll(node: PeachNode, props: ScrollProps): void
  setList(node: PeachNode, props: ListProps): void
  bindList(node: PeachNode, index: number): void
  // a root Text's paragraph (core-abi text-v1)
  setParagraph(node: PeachNode, props: ParagraphProps): void
  observe(node: PeachNode, bits: number): void
  // peach_core_focus.h: the node's focus record
  setFocus?(node: PeachNode, flags: number, tabIndex: number): void
  // peach_core_accessibility.h: data-one-id and data-one-ignore for performance spans
  setInteraction?(node: PeachNode, id: string, ignore: boolean): void
  addRecognizer(node: PeachNode, desc: RecognizerDesc): PeachRecognizer
  // replaces a recognizer's record; its kind stays
  setRecognizer(recognizer: PeachRecognizer, desc: RecognizerDesc): void
  removeRecognizer(recognizer: PeachRecognizer): void
  // a failed commit leaves the transaction open for abandon
  commit(): void
  abandon(): void
}

export type DOMSelectSpec = {
  options: readonly { key: string; label: string; disabled: boolean }[]
  selection: string
  label: string
  hint?: string
  id: string
  disabled: boolean
  acknowledged: number
}

export type VideoSnapshot = {
  currentTime: number
  duration: number | null
  videoWidth: number
  videoHeight: number
  paused: boolean
  ended: boolean
  seeking: boolean
}

export type NativeContainerEvent = { event: string; payload: Record<string, unknown> }
export type NativeContainerSpec = {
  kind: string
  payload: Uint8Array
  // payload omits the model when its identity matches the committed record
  update?: { model: object; full(): Uint8Array }
  onEvent(event: NativeContainerEvent): void
}

export type PeachCssTextStyle = {
  fontSize: number
  color: [number, number, number, number]
  caret: [number, number, number, number] | null
  placeholder: [number, number, number, number] | null
}

export type SliderThumb = readonly [
  width: number,
  height: number,
  radiusX: number,
  radiusY: number,
  borderWidth: number,
  // 0xAARRGGBB
  color: number,
  borderColor: number,
  opacity: number,
]

export const SliderPart = { track: 1, thumb: 2 } as const
// the parts the page draws, and the thumb where it is one of them
export type SliderParts = readonly [drawn: number, ...thumb: SliderThumb]

export type PeachResizeBox = readonly [
  x: number,
  y: number,
  width: number,
  height: number,
  borderWidth: number,
  borderHeight: number,
  deviceWidth: number,
  deviceHeight: number,
]

export interface PeachHtmlGeometry {
  nodeBoundingClientRect(node: PeachNode): PeachRect
  nodeGeometry(node: PeachNode): PeachNodeGeometry
  resizeBox?(node: PeachNode): PeachResizeBox
  cssTextStyle?(node: PeachNode): PeachCssTextStyle | null
  // an intersection observer registration; root NODE_NONE is the viewport.
  // margins are top, right, bottom, left, with bit i of percentSides making
  // margin i a percentage; thresholds ascend
  observeIntersection(
    id: number,
    target: PeachNode,
    root: PeachNode,
    margins: readonly number[],
    percentSides: number,
    thresholds: readonly number[],
  ): void
  unobserveIntersection(id: number): void
  // what the registration's last intersection event reported
  readIntersection(id: number): PeachIntersection
  // scrollIntoView's offset for each scroll container around the node, innermost first
  scrollIntoView(
    node: PeachNode,
    block: ScrollAlign,
    inline: ScrollAlign,
  ): PeachScrollTarget[]
}

export type DOMInputEvents = [
  change: (
    value: string | boolean | number,
    eventCount: number,
    revision: number,
  ) => void,
  focusChange: (focused: boolean, eventCount: number, revision: number) => void,
  selectionChange: (start: number, end: number, revision: number) => void,
  submit: () => void,
  paste?: (items: unknown[]) => boolean,
]

export interface StorageHost {
  length(): number
  key(index: number): string | null
  get(key: string): string | null
  set(key: string, value: string): void
  remove(key: string): void
  clear(): void
}

export interface NativeControlHost {
  iframeContainer?(
    attributes: ReadonlyMap<string, string>,
    onLoad: () => void,
  ): NativeContainerSpec
  configureSelect?(
    node: PeachNode,
    spec: DOMSelectSpec,
    change: (key: string, eventCount: number) => void,
  ): void
  supportsInput?(type: InputType): boolean
  configureInput?(
    node: PeachNode,
    spec: DOMInputSpec,
    serialized: string,
    ...events: DOMInputEvents
  ): void
  configureTextarea?(
    node: PeachNode,
    spec: DOMTextInputSpec,
    ...events: DOMInputEvents
  ): void
  clearDOMControl?(node: PeachNode): void
  // a button element, whose host draws the system's button when the core asks for it
  configureButton?(node: PeachNode): void
  queueNativeContainer?(
    txn: Pick<Commit, 'setNativeContainer'>,
    node: PeachNode,
    spec: NativeContainerSpec,
    previous?: NativeContainerSpec,
  ): void
  observeNativeContainer?(
    node: PeachNode,
    spec: NativeContainerSpec,
    previous?: NativeContainerSpec,
    // the nearest ancestor that is itself a native container
    parent?: PeachNode | null,
  ): void
  releaseNativeContainer?(node: PeachNode): void
  flushNativeContainerUpdates?(): void
  configureProgress?(node: PeachNode, spec: DOMProgressSpec): void
  registerPresentationBack?(dismiss: () => void): () => void
  presentationContentSlot?: false
  configurePresentation?(
    anchor: PeachNode,
    content: { node: PeachNode; slot: PeachNode },
    spec: {
      kind: 'dialog' | 'popover'
      open: boolean
      revision: number
      acknowledged: number
      manual?: boolean
      source?: PeachNode
      contentSize?: { width: number; height: number }
      contentRect?: PeachRect
    },
    onDismiss: (eventCount: number, revision: number) => void,
    shouldDismiss: (revision: number) => boolean,
  ): void
  clearPresentation?(anchor: PeachNode): void
  configureDisclosure?(
    node: PeachNode,
    spec: {
      label: string
      id: string
      accessibilityLabel?: string
      open: boolean
      acknowledged: number
      revision: number
    },
    change: (open: boolean, eventCount: number, revision: number) => void,
  ): void
}

export interface PeachCore extends Partial<PeachHtmlGeometry>, NativeControlHost {
  readonly localStorage?: StorageHost
  pointerType?(surface: PeachSurface): 'mouse' | undefined
  // the node's accessibility record, which the core derives for an HTML element
  accessibilityRecord?(node: PeachNode): AccessibilityProps | undefined
  accessibilityDetails?(node: PeachNode, props: AccessibilityProps): AccessibilityDetails
  // the name and description a native core computes for the node, from its labels and relations
  accessibilityName?(node: PeachNode): { name: string; description: string }
  activateAccessibility?(node: PeachNode): void
  videoState?(node: PeachNode): VideoSnapshot | null
  videoCommand?(node: PeachNode, command: 'play' | 'pause' | 'seek', time?: number): void
  readonly abiVersion: number
  prepareMarkdown?(): Promise<void>
  extension(name: string): number
  styleSchema(): number
  createSurface(device: PeachDevice): PeachSurface
  setDevice(surface: PeachSurface, device: PeachDevice): void
  // the app moved between foreground and background (peach_core_app_state);
  // native hosts report it through the C ABI themselves
  appState?(state: AppState, timeMs: number): void
  setRoot(surface: PeachSurface, root: PeachNode): void
  destroySurface(surface: PeachSurface): void
  begin(surface: PeachSurface): PeachTxn
  prepareCommitSlots?(count: number): boolean
  // on a core answering streamed-commit-v1, resultWords 0 hands down finished rows
  // of a commit still being written (a view at their offset in it) with its payload
  // so far, and returns nothing to read; the commit then applies whole
  applyCommit?(
    surface: PeachSurface,
    commands: Uint32Array,
    payload: Uint8Array,
    resultWords: number,
  ): Uint32Array
  cssMaskSupports?(property: string, value: string): boolean
  cssAnimate?(node: PeachNode, frames: Uint8Array, timing: AnimationTiming): number
  cssAnimation?(
    node: PeachNode,
    id: number,
    command: AnimationCommand,
    value: number,
  ): AnimationState
  /**
   * Triples of a number that stays the effect's own while it runs, its end time and the
   * milliseconds left of it. A paused effect has -1 left.
   */
  animationTimes?(node: PeachNode): ArrayLike<number>
  computedStyle?(node: PeachNode): Uint8Array
  /** What the page draws of a range, or null where both parts are the platform's. */
  sliderParts?(node: PeachNode): SliderParts | null
  // compile turns the selector into a stylesheet record for a core that matches in its own
  // engine; the DOM client supplies it so light hosts never bundle the CSS compiler
  querySelector(
    node: PeachNode,
    query: SelectorQuery,
    selector: string,
    compile: (selector: string, schema: number) => Uint8Array,
  ): PeachNode[]
  // focuses node (0 blurs) in the core's focus owner; a script caller dispatches the change
  focus?(surface: PeachSurface, node: PeachNode, origin: FocusOrigin): PeachFocusChange
  // the focused node (0 for none) and whether it matches :focus-visible
  focused?(surface: PeachSurface): { node: PeachNode; visible: boolean }
  setFocusClient?(client: PeachFocusClient | null): void
  // a hardware key from a host that runs in javascript; returns whether it was handled
  key?(surface: PeachSurface, key: PeachHostKey, hostText?: boolean): boolean
  // one longhand as getComputedStyle reads it (peach_node_computed_value), ''
  // for a property the core does not serialize
  computedValue?(node: PeachNode, property: string): string
  // pseudoStates bits only the client knows, such as :popover-open and :modal
  cssState?(surface: PeachSurface, node: PeachNode, set: number, clear: number): void
  // the pseudo-class bits, in pcssContract's pseudoStates order, the node matches now
  cssReadState?(node: PeachNode): number
  cssViewTransition?(
    surface: PeachSurface,
    stage: ViewTransitionStage,
    onFinish?: () => void,
    types?: readonly string[],
  ): number | boolean
  selection?(
    surface: PeachSurface,
    command: number,
    request: Uint8Array,
    reply: Uint8Array,
  ): number
  gpuCanvas?(node: PeachNode, canvas: object): GPUCanvasContext | null
  resetGPUCanvas?(context: GPUCanvasContext): void
  releaseGPUCanvas?(context: GPUCanvasContext): void
  nodeFrame(node: PeachNode): PeachRect
  nodeClientRects?(node: PeachNode): PeachRect[]
  nodeVector?(node: PeachNode): Uint8Array
  nodeContentSize?(node: PeachNode): { width: number; height: number } | undefined
  videoIntrinsicSize?(
    source: string,
    signal: AbortSignal,
  ): Promise<{ width: number; height: number } | undefined>
  fontZeroAdvance?(family: string, size: number, weight: number, italic: number): number
  styleViewport?(): StyleViewport
  // the compiled media query list (encodeCSSQueries, one media program) applies
  mediaMatch?(query: Uint8Array): boolean
  observeStyleViewport?(change: () => void): () => void
  hitTest?(
    surfaceX: number,
    surfaceY: number,
    surface: PeachSurface,
    root?: PeachNode,
  ): PeachNode
  // peach_core_dom_route.h: writes the handler steps a DOM event of `type`
  // (DOM_ROUTE_TYPES index) at `target` runs into `out`, DOM_ROUTE_STEP_BYTES
  // each, and returns how many there are
  domRoute?(
    target: PeachNode,
    type: number,
    flags: number,
    out: Uint8Array,
    related?: PeachNode,
  ): number
  // a native host runs its next frame through the client's dispatch even when
  // the core queued no event; a web host dispatches every frame
  requestFrame?(): void
  openLink?(href: string): void
  // the document element's dir ('ltr', 'rtl', or '' to follow the system), which the host's
  // native chrome follows
  documentDirection?(dir: string): void
  domText?(
    node: PeachNode,
    command: number,
    request: Uint8Array,
    reply: Uint8Array,
  ): number
  domTextDidEdit?(
    node: PeachNode,
    value: string,
    start: number,
    end: number,
    kind: number,
    data: string | null,
  ): void
  domTextComposition?(node: PeachNode, phase: number, data: string): void
  observeScrollReport?(node: PeachNode, report: ScrollReportHandler | null): void
  scrollReportInteraction?(): boolean
  scrollTo(node: PeachNode, x: number, y: number, allowOverflow?: boolean): void
  // an animated scroll to an offset, the host scroll view's own where it has one
  // (UIKit setContentOffset:animated:) and the core's timed scroll otherwise,
  // ending with a momentumEnded scroll event
  animateScroll?(node: PeachNode, x: number, y: number): void
  setNestedScrollHandler(handler: NestedScrollHandler | null): void
  nestedScroll(request: NestedScrollRequest): NestedScrollResult
  pointer(
    surface: PeachSurface,
    phase: PointerPhase,
    pointer: number,
    x: number,
    y: number,
    timeMs: number,
  ): void
  pointers(
    surface: PeachSurface,
    phase: PointerPhase,
    points: readonly PeachPointerPoint[],
    timeMs: number,
  ): void
  // peach_input_hover: a pointer moving with nothing pressed
  hover(
    surface: PeachSurface,
    phase: HoverPhase,
    pointer: number,
    x: number,
    y: number,
    timeMs: number,
  ): void
  // peach_input_wheel_resolve: the answer a wheel event's `held` waits on
  wheelResolve(surface: PeachSurface, held: number, prevented: boolean): void
  drainEvents(): PeachEvent[]
  // peach_core_set_recognizer_state: gesture handler's allowed transitions, outside any open
  // transaction; pointers below zero report the recognizer's own count
  setRecognizerState(
    recognizer: PeachRecognizer,
    state: GestureState,
    pointers?: number,
  ): void
  resourceCreate(url: string): PeachResource
  resourceRelease(resource: PeachResource): void
  resourceRead(resource: PeachResource): PeachResourceInfo
  // the closure motion extension (peach_closure_motion): from the next frame on, the node's
  // translateY is the kernel's output instruction, its input slot 0 the frame time. at most 64
  // instructions and 1,024 pool numbers, outside any open transaction.
  // a scroll binding replaces input slot 0 with that node's offset in points.
  motion(node: PeachNode, kernel: Kernel, output: number, scroll?: MotionScroll): void
  frame(surface: PeachSurface, timeMs: number): void
  // adds a face under family, as a css @font-face rule names it, else under
  // the family its name table carries
  font(bytes: Uint8Array, family?: string): Promise<void>
  destroy(): void
}

export const COMMIT_WORDS = 12

// a style record entry: uint32 field, uint32 unit, four float64 values
export const STYLE_ENTRY_BYTES = 40
export const StyleUnit = {
  number: 0,
  point: 1,
  percent: 2,
  auto: 3,
  unset: 4,
  text: 6,
  dark: 5,
  numbers: 7,
  list: 8,
  argb: 9,
} as const
export type StyleUnit = (typeof StyleUnit)[keyof typeof StyleUnit]
export const TransformUnit = {
  matrix0: 32,
  matrix1: 33,
  matrix2: 34,
  matrix3: 35,
  translateX: 40,
  translateY: 41,
  translateZ: 42,
  scaleX: 43,
  scaleY: 44,
  scaleZ: 45,
  rotateX: 46,
  rotateY: 47,
  rotateZ: 48,
  perspective: 49,
  skewX: 50,
  skewY: 51,
  translateXPercent: 52,
  translateYPercent: 53,
} as const
export type TransformUnit = (typeof TransformUnit)[keyof typeof TransformUnit]
