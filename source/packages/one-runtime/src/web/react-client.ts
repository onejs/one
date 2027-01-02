import {
  createContext,
  createElement,
  version,
  type Attributes,
  type ReactElement,
  type ReactNode,
  type Ref,
} from 'react'
import {
  recordDevRenders,
  renderDiagnosticsActive,
  renderHighlightsEnabled,
} from '../../../one-v3/src/devMenu/inspect'
import { resolveImageURL } from '../../../one-v3/src/platform/nativeImageSource'
import {
  summarizeComponentRenders,
  type ProfilerCommitEntry,
  type ProfilerCommitTiming,
  type ProfilerComponentEntry,
} from '../../../one-v3/src/platform/profiler/reactCommits'
import { createRenderer, workDepth } from '../../../one-v3/src/react-runtime/reconciler'
import {
  isDiscreteInputEvent,
  runWithInput,
  type ComponentRender,
} from '../../../one-v3/src/react-runtime/renderDiagnostics'
import { runtimeScheduler } from '../../../one-v3/src/react-runtime/scheduler'
import {
  installRuntimeScheduler,
  renderWithFrame,
} from '../core/native/runtime-scheduler'
import { styleField } from '../core/style/schema'
import { STYLE_SCHEMA } from '../core/style/style-schema'
import {
  NO_REACT_LISTEN,
  ReactListenOther,
  type ElementFacts,
  type ReactListen,
} from '../core/web/css-records'
import {
  animateElement,
  elementAnimations,
  releaseAnimations,
  finishAnimation,
  type ElementAnimation as ScriptAnimation,
} from '../core/web/dom-animations'
import {
  ElementAttributes,
  attributes,
  elementFacts,
  reactWroteAttributes,
} from '../core/web/dom-attributes'
import {
  fillFormData,
  formControls,
  formOwner,
  isFormControl,
  registerDOMForm,
  setCustomValidity,
  validateForm,
  validationMessage,
  validity,
  verifySubmitter,
  willValidate,
} from '../core/web/dom-form'
import { ElementImage, imageSettled } from '../core/web/dom-image'
import { reactInlineStyle } from '../core/web/dom-inline-style'
import { deliverIntersections, intersectionChanged } from '../core/web/dom-intersection'
import { DOMList } from '../core/web/dom-list'
import {
  observesMutation,
  recordMutation,
  transferRegistrations,
} from '../core/web/dom-mutations'
import {
  domControlName,
  forgetDOMControlName,
  renamedDOMControls,
} from '../core/web/dom-name'
import {
  deliverResizeObservations,
  markResizeCommit,
  markResizeTarget,
  resizeEventType,
  resizeObserve,
  ResizeObserver,
} from '../core/web/dom-observers'
import {
  DOMPointers,
  MOUSE_TYPES,
  POINTER_TYPES,
  type PointerProps,
} from '../core/web/dom-pointer'
import { domProgress } from '../core/web/dom-progress'
import {
  DOM_ROUTE_INDEX,
  DOM_ROUTE_STEP_BYTES,
  DomListenFlag,
  DomRouteFlag,
  DomStep,
  MOTION_TYPES,
  sameDomListen,
  type DomListen,
} from '../core/web/dom-route-record'
import { domScrollPhase } from '../core/web/dom-scroll'
import {
  commitDOMSelect,
  domOptionSelected,
  domOptionValue,
  domSelectOptions,
  domSelectValue,
  domSelectedIndex,
  releaseDOMSelect,
  writeDOMSelect,
} from '../core/web/dom-select'
import { PeachSelection } from '../core/web/dom-selection'
import {
  domSvgContent,
  domSvgDimension,
  domSvgShape,
  domSvgViewBox,
} from '../core/web/dom-svg'
import {
  tableCollection,
  tableIndex,
  tableSpan,
  tableSpanValue,
} from '../core/web/dom-tables'
import { DOMVideo, type VideoProps } from '../core/web/dom-video'
import { readHandle } from '../core/web/handle'
import { getNativeCssCompiler } from '../core/web/pcss-runtime'
import { PCSS_MAGIC, PCSS_VERSION } from '../core/web/pcssContract'
import { pseudoStates } from '../core/web/pcssContract'
import { sameRecord } from '../ios/container-record'
import {
  bindText,
  bindStyleValue,
  batchBindings,
  flushValues,
  hasLiveValues,
  styleBindingField,
  isValue,
  isStyleBinding,
  motionBindings,
  writtenStyleField,
  type StyleBinding,
  type Value,
  type ValueStyleEntry,
} from '../value/client'
import { accessibilityRecord } from './accessibility-record'
import { canvasStyleEntries, type CanvasStyleProps } from './canvas-style'
import { readStyleFields, style, styleRecord, type StyleEntry } from './client'
import { Commit } from './commit'
import {
  AccessibilityAction,
  AccessibilityFlag,
  AccessibilityRelations,
  DOM_LONG_PRESS,
  DOM_TAP,
  EventType,
  DEFAULT_PARAGRAPH,
  GestureState,
  modifierKeys,
  NODE_NONE,
  NodeKind,
  Observe,
  RecognizerFlag,
  RecognizerKind,
  ScrollPhase,
  SelectorQuery,
  StyleUnit,
  TransformUnit,
  Toggle,
  TouchPhase,
  type NativeContainerEvent,
  type NativeContainerSpec,
  type PeachCore,
  type PeachHtmlGeometry,
  type PeachEvent,
  type PeachFrameEvent,
  type PeachGestureEvent,
  type PeachWheelEvent,
  type PeachNode,
  type PeachRect,
  type PeachRecognizer,
  type PeachResource,
  type PeachResourceEvent,
  type PeachScrollEvent,
  type PeachSurface,
  type PeachTouchEvent,
  type RecognizerDesc,
  type ParagraphProps,
  type PolylineProps,
  type ScrollProps,
  type ListProps,
  type PeachListRangeEvent,
  type PeachListProjectionEvent,
  type AccessibilityProps,
  type AccessibilityDetails,
  type PeachCssMotionEvent,
  type PeachAccessibilityActionEvent,
  type PeachHostKey,
  type PeachFocusChange,
  FocusFlag,
  FocusOrigin,
} from './coreContract'
import { EventTarget } from './dom-event-target'
import {
  addListener,
  hasBlockingListener,
  hasListener,
  dispatchOuter,
  dispatchPath,
  dispatchReact,
  dispatchReactPhases,
  dispatchRoute,
  elementPath,
  listenerMasks,
  listensFor,
  outerListenerMasks,
  outerTargetList,
  outerListensFor,
  REACT_PROPS,
  REACT_PROP_TYPES,
  reactHandler,
  removeEventListenerFrom,
  Event as WebEvent,
  InputEvent as WebInputEvent,
  ClipboardEvent as WebClipboardEvent,
  CompositionEvent as WebCompositionEvent,
  PointerEvent as WebPointerEvent,
  AnimationEvent as WebAnimationEvent,
  TransitionEvent as WebTransitionEvent,
  WheelEvent as WebWheelEvent,
  SubmitEvent as WebSubmitEvent,
  KeyboardEvent as WebKeyboardEvent,
  watchOuterListeners,
} from './dom-events'
import {
  acceptTokens,
  chosenFiles,
  FileList,
  pickFiles,
  setChosenFiles,
} from './dom-file'
import {
  commitDOMChecked,
  commitDOMInput,
  commitDOMInputs,
  domCheckedSeeded,
  domInputChecked,
  domInputDefaultValue,
  domInputLength,
  domInputSelection,
  hasNativeDOMInput,
  isHiddenFormProxyInput,
  lastDOMInputSpec,
  markDOMInputSelection,
  domInputValue,
  inputType,
  isCheckable,
  isTextInput,
  releaseDOMInput,
  writeDOMInput,
  reviseDOMInputFocus,
  reviseDOMInputSelection,
} from './dom-input'
import { domDisabled, type DOMStateChange } from './dom-state'
import { domLabel, replaceDOMText, type SelectionMode } from './dom-text'
import { createPeachDocument, type PeachDocument } from './dom-view-transition'
import {
  document as domDocument,
  documentAppState,
  documentRoot,
  rootWindow,
  type DOMDocument,
} from './dom-window'
import { nativeClipboardData } from './native-paste'
import { resolveRnStyle, type RnStyleDeclarations } from './rn-inline-style'
import { compositionEvents, textEditTypes } from './text-contract'
import type {
  DetachedHostTree,
  HostPreparation,
  RuntimeScheduler,
  Work,
} from '../../../one-v3/src/react-runtime/hostContract'
import type { AriaStateProps } from '../core/web/dom-accessibility'
import type Reconciler from 'react-reconciler'

const compileDOMSelector = (source: string, fingerprint: number) =>
  getNativeCssCompiler().compileDOMSelector(source, fingerprint)
import {
  staticTemplateBytes,
  staticTemplateTags,
  staticTemplates,
} from '../core/web/static-template'
import {
  flushNativeStylesheetUpdates,
  getNativeStylesheets,
  subscribeNativeStylesheets,
  type NativeStylesheet,
} from '../one/native-stylesheets'
import {
  notifyReactRenderError,
  onReactRenderError,
  reportReactRenderError,
} from './render-errors'
import type { HostProps as ReactHostProps } from '../../../one-v3/src/react-runtime/hostContract'
import type { SvgNode, SvgShape } from '../core/vector/svgContentContract'

// React as one client of the core: each commit is
// one transaction. a node is created when its instance first reaches a
// committed tree, never during render, so a render React discards or a
// suspended tree it keeps never holds a speculative node a commit would reap.
// the root owns a surface-filling box. html-only roots place their children in
// block flow.

declare global {
  var __oneInternalReactCommit: ((begin: boolean) => void) | undefined
  var __oneProfilerDrainReactCommits: (() => string) | undefined
}

type BufferedProfilerCommit =
  | ProfilerCommitEntry
  | (ProfilerCommitTiming & {
      interactionAtCommit: boolean
      renders: readonly ComponentRender[]
    })

const profilerCommits: BufferedProfilerCommit[] = []
const MAX_PROFILER_COMMITS = 512
let profilerCommitHead = 0

function recordProfilerCommit(commit: BufferedProfilerCommit) {
  if (profilerCommits.length < MAX_PROFILER_COMMITS) profilerCommits.push(commit)
  else {
    profilerCommits[profilerCommitHead] = commit
    profilerCommitHead = (profilerCommitHead + 1) % MAX_PROFILER_COMMITS
  }
}

type InspectableFiber = {
  tag?: number
  type?:
    | {
        displayName?: string
        name?: string
        render?: { displayName?: string; name?: string }
        type?: { displayName?: string; name?: string }
      }
    | string
    | null
  flags?: number
  actualDuration?: number
  alternate?: InspectableFiber | null
  child?: InspectableFiber | null
  sibling?: InspectableFiber | null
  return?: InspectableFiber | null
  stateNode?: unknown
}

export function fiberDisplayName(fiber: InspectableFiber): string | null {
  const { tag, type } = fiber
  if (typeof type === 'function') {
    const fn: { displayName?: string; name?: string } = type
    return fn.displayName || fn.name || null
  }
  if (type && typeof type === 'object')
    return (
      type.displayName ||
      type.name ||
      type.render?.displayName ||
      type.render?.name ||
      type.type?.displayName ||
      type.type?.name ||
      null
    )
  return tag === 0 || tag === 1 || tag === 11 || tag === 14 || tag === 15
    ? 'Anonymous'
    : null
}

function isInspectableFiber(value: unknown): value is InspectableFiber {
  return Boolean(value) && typeof value === 'object'
}

function asFiberRoot(root: unknown): { current?: InspectableFiber | null } | undefined {
  if (!root || typeof root !== 'object' || !('current' in root)) return undefined
  return {
    get current() {
      return isInspectableFiber(root.current) ? root.current : null
    },
  }
}

function collectCommittedComponents(
  rootFiber: InspectableFiber | null | undefined,
): ProfilerComponentEntry[] {
  if (!rootFiber) return []
  const byName = new Map<string, ProfilerComponentEntry>()
  const stack: InspectableFiber[] = [rootFiber]
  while (stack.length > 0) {
    const fiber = stack.pop()!
    const { tag, flags = 0, alternate: alt } = fiber
    if ((tag === 0 || tag === 1 || tag === 11 || tag === 15) && (flags & 1) !== 0) {
      const actual =
        typeof fiber.actualDuration === 'number' && fiber.actualDuration > 0
          ? fiber.actualDuration
          : 0
      const name = fiberDisplayName(fiber)
      if (name) {
        const prev = byName.get(name)
        if (prev) {
          prev.count += 1
          prev.durationMs += actual
        } else byName.set(name, { name, count: 1, durationMs: actual })
      }
    }
    if (fiber.sibling) stack.push(fiber.sibling)
    if (fiber.child && fiber.child !== alt?.child) stack.push(fiber.child)
  }
  return [...byName.values()]
}

const inspectableRoots = new Set<{ current?: InspectableFiber | null }>()

export function stockFiberRoots() {
  return inspectableRoots.values()
}

globalThis.__oneProfilerDrainReactCommits = () => {
  if (!profilerCommits.length) return '[]'
  const commits = profilerCommitHead
    ? profilerCommits.slice(profilerCommitHead)
    : profilerCommits
  for (let index = 0; index < profilerCommitHead; index++)
    commits.push(profilerCommits[index]!)
  const out = JSON.stringify(
    commits.map((commit): ProfilerCommitEntry => {
      if ('components' in commit) return commit
      const { renders, ...timing } = commit
      return { ...timing, components: summarizeComponentRenders(renders, true) }
    }),
  )
  profilerCommits.length = 0
  profilerCommitHead = 0
  return out
}

type HostProps = {
  ref?: Ref<PeachInstance>
  portalTarget?: PeachInstance
  style?: readonly ValueStyleEntry[]
  rnStyle?: unknown
  styleBindings?: readonly StyleBinding[]
  detachPointerEvents?: boolean
  hiddenDisplay?: StyleEntry | string
  // peach_txn_observe bits beyond those a handler below implies
  observe?: number
  recognizer?: RecognizerDesc
  onGesture?: (event: PeachGestureEvent) => void
  onTouch?: (event: PeachTouchEvent) => void
  onFrame?: (event: PeachFrameEvent) => void
  onChildFrame?: (event: PeachFrameEvent) => void
  onListProjection?: (event: PeachListProjectionEvent) => void
  accessibility?: AccessibilityProps
  onAccessibilityAction?: (event: PeachAccessibilityActionEvent) => void
  // a native text field the host makes first responder; it takes focus as an input does
  nativeField?: boolean
  focusInert?: boolean
  // shown outside the page, as in the keyboard's window: a tap inside keeps focus
  pressKeepsFocus?: boolean
  cssStyle?: object
  // the data-one-id and data-one-ignore a performance span resolves its target from
  interactionId?: string
  interactionIgnore?: boolean
}
export type ListContentProps = HostProps &
  Pick<BoxProps, 'nativeContainer'> & {
    list: ListProps
    onListRange: (event: PeachListRangeEvent) => void
    onChildListProjection?: (event: PeachListProjectionEvent, row: PeachInstance) => void
    children?: ReactNode
  }
export type ListRowProps = BoxProps & { listIndex: number; listKey?: string }
export type BoxProps = HostProps & {
  children?: ReactNode
  polyline?: PolylineProps
  vector?: Uint8Array
  nativeContainer?: NativeContainerSpec
}
// nested Text children become spans of the root Text and other children its
// inline views (core-abi text-v1)
export type TextProps = HostProps & {
  children?: ReactNode | Value<string>
  paragraph?: ParagraphProps
}
export type ImageProps = HostProps & {
  source?: string
  onLoad?: (event: PeachResourceEvent) => void
  onError?: (event: PeachResourceEvent) => void
}
export type ScrollViewProps = BoxProps & {
  scroll?: ScrollProps
  onScroll?: (event: PeachScrollEvent) => void
}
type Props = Omit<BoxProps, 'children'> &
  Omit<TextProps, 'children'> &
  ImageProps &
  Omit<ScrollViewProps, 'children'> &
  Omit<Partial<ListContentProps>, 'children'> & {
    children?: ReactNode | Value<unknown>
    listIndex?: number
    listKey?: string
    svgRoot?: SvgRoot
    svgShape?: SvgShape
  }
type SvgRoot = (nodes: SvgNode[]) => Uint8Array

type AriaBoolean = boolean | 'true' | 'false'
type DOMProps = VideoProps &
  PointerProps<PeachInstance> &
  AriaStateProps & {
    peachStylesheet?: NativeStylesheet
    style?: object
    motion?: object
    canvasStyle?: CanvasStyleProps
    className?: string
    children?: unknown
    id?: string
    role?: string
    lang?: string
    dir?: string
    'aria-label'?: string
    'aria-description'?: string
    'aria-labelledby'?: string
    'aria-describedby'?: string
    'aria-controls'?: string
    'aria-activedescendant'?: string
    'aria-owns'?: string
    'aria-errormessage'?: string
    'aria-hidden'?: AriaBoolean
    'aria-modal'?: AriaBoolean
    'aria-disabled'?: AriaBoolean
    'aria-checked'?: AriaBoolean | 'mixed'
    'aria-selected'?: AriaBoolean
    'aria-busy'?: AriaBoolean
    'aria-expanded'?: AriaBoolean
    'aria-live'?: 'off' | 'polite' | 'assertive'
    'aria-atomic'?: AriaBoolean
    'aria-relevant'?: string
    'aria-valuemin'?: number
    'aria-valuemax'?: number
    'aria-valuenow'?: number
    'aria-valuetext'?: string
    hidden?: boolean
    inert?: boolean
    disabled?: boolean
    href?: string
    src?: string
    // an iframe's document, sandbox, permissions policy and referrer policy
    srcDoc?: string
    sandbox?: string
    allow?: string
    referrerPolicy?: string
    title?: string
    poster?: string
    alt?: string
    width?: number | string
    height?: number | string
    viewBox?: string
    preserveAspectRatio?: string
    transform?: string | readonly number[]
    transformOrigin?: string | number
    'transform-origin'?: string | number
    colSpan?: number | string
    rowSpan?: number | string
    span?: number | string
    label?: string
    name?: string
    selected?: boolean
    value?: string | number
    defaultValue?: string | number
    type?: string
    checked?: boolean
    defaultChecked?: boolean
    min?: string | number
    max?: string | number
    step?: string | number
    placeholder?: string
    readOnly?: boolean
    required?: boolean
    multiple?: boolean
    accept?: string
    size?: number
    list?: string
    open?: boolean
    popover?: string
    popoverTarget?: string
    popoverTargetAction?: 'show' | 'hide' | 'toggle'
    onPaste?: (event: DOMEvent<'paste'> & WebClipboardEvent) => void
    onPasteCapture?: (event: DOMEvent<'paste'> & WebClipboardEvent) => void
    onInput?: (event: DOMValueEvent) => void
    onBeforeInput?: (event: DOMEvent<'beforeinput'> & WebInputEvent) => void
    onChange?: (event: DOMValueEvent) => void
    onClick?: (event: DOMClickEvent) => void
    onClickCapture?: (event: DOMClickEvent) => void
    onSubmit?: (event: DOMSubmitEvent) => void
    onSubmitCapture?: (event: DOMSubmitEvent) => void
    onFocus?: (event: DOMFocusEvent) => void
    onFocusCapture?: (event: DOMFocusEvent) => void
    onBlur?: (event: DOMFocusEvent) => void
    onBlurCapture?: (event: DOMFocusEvent) => void
    onKeyDown?: (event: DOMKeyboardEvent) => void
    onKeyDownCapture?: (event: DOMKeyboardEvent) => void
    onKeyUp?: (event: DOMKeyboardEvent) => void
    onKeyUpCapture?: (event: DOMKeyboardEvent) => void
    contentEditable?: boolean | 'true' | 'false' | 'plaintext-only'
    tabIndex?: number
    form?: string
    onToggle?: (event: DOMToggleEvent) => void
    onClose?: (event: DOMDialogEvent) => void
    onCancel?: (event: DOMDialogEvent) => void
    'data-testid'?: string
    'data-one-id'?: string
    'data-one-ignore'?: AriaBoolean
    'data-one-keyboard-dismiss-offset'?: number | string
    htmlFor?: string
    autoCapitalize?: string
    autoCorrect?: string
    spellCheck?: boolean | 'true' | 'false'
    maxLength?: number
    minLength?: number
    rows?: number
    inputMode?: string
    enterKeyHint?: string
    autoComplete?: string
    onSelect?: (event: DOMEvent<'select'>) => void
    onSelectCapture?: (event: DOMEvent<'select'>) => void
    onScroll?: (event: DOMEvent<'scroll'>) => void
    onScrollCapture?: (event: DOMEvent<'scroll'>) => void
    autoFocus?: boolean
  }
type RenderProps = Props | DOMProps
type DOMInstance = {
  tag: string
  props: DOMProps
  motionSource?: unknown
  motionStyle?: ReturnType<typeof motionBindings>
  canvasStyleSource?: CanvasStyleProps
  canvasStyleEntries?: readonly StyleEntry[]
  combinedStyle?: readonly ValueStyleEntry[]
  svg?: {
    input: Omit<Parameters<typeof domSvgContent>[0], 'nodes'>
    root: SvgRoot
    bytes?: Uint8Array
  }
  svgSize?: { width: number; height: number }
}

type DOMEvent<Type extends string> = WebEvent & {
  type: Type
  target: PeachInstance
  currentTarget: PeachInstance | null
}
export type DOMValueEvent = DOMEvent<'input' | 'change'>
type DOMClickEvent = WebPointerEvent & DOMEvent<'click'>
type DOMSubmitEvent = DOMEvent<'submit'> & { submitter: PeachInstance | null }
// React's onFocus and onBlur, which bubble as focusin and focusout do
type DOMFocusEvent = DOMEvent<'focus' | 'blur' | 'focusin' | 'focusout'> & {
  relatedTarget: PeachInstance | null
}
type DOMKeyboardEvent = DOMEvent<'keydown' | 'keyup'> &
  Omit<PeachHostKey, 'type'> & { getModifierState(key: string): boolean }

type DOMToggleEvent = DOMEvent<'toggle'> & {
  oldState: 'open' | 'closed'
  newState: 'open' | 'closed'
}

type DOMToggleState = { open: boolean; toggleFrom?: boolean; toggleTask?: object }

type DOMDetails = DOMToggleState & {
  // the native disclosure that stands in for the summary, where the core has one
  header?: PeachInstance
  authoredOpen: boolean
  // created in this commit and not yet checked against its group
  joining?: boolean
  acknowledged: number
  revision: number
  configured?: string
}

type DOMDialogEvent = DOMEvent<'cancel' | 'close'>

type DOMPresentation = DOMToggleState & {
  kind: 'dialog' | 'popover'
  anchor: PeachInstance
  contentBox?: PeachInstance
  outsidePress?: PeachInstance
  removeBack?: () => void
  host?: PeachInstance
  // the width a popover's content fits in: the page's, less the 10pt uikit keeps on each side
  room?: number
  triggerFrame?: PeachRect
  source?: PeachNode
  authoredOpen: boolean
  acknowledged: number
  revision: number
  approvedDismissal?: number
  configured?: string
  mountedOpen?: boolean
  // opened by showModal() rather than the open attribute
  modal?: boolean
  cssStates?: number
}

const KINDS = {
  'peach-box': NodeKind.box,
  'peach-text': NodeKind.text,
  'peach-image': NodeKind.image,
  'peach-scroll': NodeKind.scroll,
  'peach-list': NodeKind.box,
  'peach-list-row': NodeKind.box,
  'peach-leaf': NodeKind.leaf,
  'peach-vector': NodeKind.vector,
} as const
const hostKinds = new Map(Object.entries(KINDS))

// a native component a platform implements as a host type (react-native-screens'
// RNSTabsHostIOS): its node is a box, and its native container record is written
// from its own props and its children's once their nodes resolve
export type ContainerHostChild = { node: PeachNode; type?: string; props: object }
export type ContainerHostType = {
  kind: string
  box(props: object): Props
  record(props: object, children: readonly ContainerHostChild[]): Uint8Array
  event(
    props: object,
    children: readonly ContainerHostChild[],
    event: NativeContainerEvent,
  ): void
}
// a child type of a container host whose props the host's record reads
export type ContainerHostPart = { box(props: object): Props }
const containerHosts = new Map<string, ContainerHostType>()
const containerParts = new Map<string, ContainerHostPart>()
export function registerContainerHost(type: string, host: ContainerHostType) {
  containerHosts.set(type, host)
}
export function registerContainerPart(type: string, part: ContainerHostPart) {
  containerParts.set(type, part)
}
const domTag = (type: string) => /^[a-z][a-z0-9]*$/.test(type)
const isDOMProps = (type: string, props: RenderProps): props is DOMProps =>
  domTag(type) && !Array.isArray(props.style)
const isReplacedNode = (type: string) =>
  type === 'img' || type === 'video' || type === 'canvas'
// a touch that leaves the slop is no longer a click
const TAP: RecognizerDesc = {
  kind: RecognizerKind.tap,
  flags: RecognizerFlag.failsPastTouchSlop,
  cancelsTouchesInView: Toggle.off,
}

const HOVER: RecognizerDesc = {
  kind: RecognizerKind.hover,
  cancelsTouchesInView: Toggle.off,
}

type VectorProps = HostProps & {
  vector?: Uint8Array
  svgRoot?: SvgRoot
  children?: ReactNode
}
type NativeLeafProps = HostProps & Pick<BoxProps, 'nativeContainer'>

declare global {
  namespace JSX {
    interface IntrinsicElements {
      'peach-box': BoxProps
      'peach-vector': VectorProps
      'peach-leaf': NativeLeafProps
      'peach-text': TextProps
      'peach-image': ImageProps
      'peach-scroll': ScrollViewProps
      'peach-list': ListContentProps
      'peach-list-row': ListRowProps
    }
  }
}

declare module 'react' {
  function createElement<Tag extends keyof JSX.IntrinsicElements & `peach-${string}`>(
    type: Tag,
    props?: (Attributes & JSX.IntrinsicElements[Tag]) | null,
    ...mounted: ReactNode[]
  ): ReactElement

  namespace JSX {
    interface IntrinsicElements {
      'peach-box': BoxProps
      'peach-vector': VectorProps
      'peach-leaf': NativeLeafProps
      'peach-text': TextProps
      'peach-image': ImageProps
      'peach-scroll': ScrollViewProps
      'peach-list': ListContentProps
      'peach-list-row': ListRowProps
    }
  }
}

export const Box = 'peach-box' as const
export const CoreContext = createContext<PeachCore | null>(null)
export const Vector = 'peach-vector' as const
// a leaf the host measures, so it may carry the native container that answers the measure
export const NativeLeaf = 'peach-leaf' as const
export const Text = 'peach-text' as const
export const Image = 'peach-image' as const
export const ScrollView = 'peach-scroll' as const
export const ListContent = 'peach-list' as const
export const ListRow = 'peach-list-row' as const

function canvasDimension(attribute: string | null, fallback: number) {
  const digits = attribute?.match(/^[\t\n\f\r ]*([+-]?\d+)/)?.[1]
  if (digits === undefined) return fallback
  const size = Number(digits)
  return size >= 0 && size <= 0x7fffffff ? size || 0 : fallback
}

// a ref's value: `node` is the core handle once the instance is committed,
// `resource` an image's current resource
export class PeachInstance extends ElementImage {
  private canvasGPU?: GPUCanvasContext
  node: PeachNode = NODE_NONE
  recognizer: PeachRecognizer = NODE_NONE
  resource: PeachResource = 0
  // what React mounted here, texts included
  readonly mounted: PeachInstance[] = []
  directText?: PeachInstance
  nativeContainer?: NativeContainerSpec
  // a platform host type's name and the props React gave it (registerContainerHost)
  host?: { type: string; props: object }
  private appliedCSSFacts?: ReturnType<typeof elementFacts<DOMProps>>
  private documentId = ''
  hasEventListener = false
  video?: DOMVideo
  declare nativeContent?: NativeContent
  beforeRemove?: (removeNow: () => void) => boolean
  offscreen = false
  containsStyle = false
  disclosureHidden = false
  topLayerHidden = false
  accessibility?: AccessibilityProps
  details?: DOMDetails
  presentation?: DOMPresentation
  preparedTree?: PreparedTree
  svgFacts?: RenderProps
  svgStyleReference?: number
  returnValue = ''
  // a non-DOM node's focus record last sent to the core, flags then tabindex;
  // the core derives an element's from its record
  focusRecord?: readonly [number, number]
  // the React handlers the element record last carried; whether the element
  // is drawn by a native control; and the host state last sent and key
  // listening it carried (element_state.h, element_accessibility.h)
  reactListen: ReactListen = NO_REACT_LISTEN
  nativeControl = false
  hostStateSent = 0
  keysSent = false
  // the DOM handlers the core routes to this node, and the listeners, route
  // parent and flags last sent
  domListen: DomListen = NO_LISTEN
  domRouteSent?: {
    listen: DomListen
    parent: PeachNode
    flags: number
    owner: PeachNode
    after: PeachNode
  }
  presents?: Parent['presents']
  valueBindings?: Map<
    number,
    { source: Value<unknown>; unit: StyleEntry['unit'] | undefined; detach(): void }
  >
  rnStyleFacts?: { style: RnStyleDeclarations }
  rnStyleBindings?: readonly StyleBinding[]
  rnStyleSources?: Map<Value<unknown>, () => void>
  parent: Parent | null = null
  // sibling anchors use scene placement even when the rendered host has gone away.
  placedPortalTarget?: PeachInstance
  constructor(
    readonly kind: NodeKind,
    public props: Props,
    readonly container: Container,
    public dom?: DOMInstance,
  ) {
    super()
    if (dom?.tag === 'style') this.containsStyle = true
    if (dom?.tag === 'form') registerDOMForm(this)
  }

  private windowAttached = false

  setWindowAttached(attached: boolean) {
    if (this.windowAttached === attached) return
    this.windowAttached = attached
    if (this.props.detachPointerEvents) {
      commitHostMutation(this, (txn) =>
        syncRnStyle(this.container, txn, this, this.props),
      )
    }
  }

  setRnStyle(txn: Commit, style: RnStyleDeclarations) {
    const nextFacts = { style }
    txn.setCssElement(this.node, '#rn', nextFacts, this.rnStyleFacts)
    this.rnStyleFacts = nextFacts
  }

  isWindowDetached() {
    return !this.windowAttached
  }

  get id() {
    return this.dom ? (elementFacts(this, this.dom.props).id ?? '') : ''
  }

  set id(id: string) {
    this.setAttribute('id', id)
  }

  protected attributesWritten(name: string, previous: string | null) {
    recordMutation(this, 'attributes', previous, name)
    if (this.container.nodes.get(this.node) !== this) return
    if (name === 'width' || name === 'height') this.resetCanvas()
    commitHostMutation(this, (txn) => {
      this.syncCSS(txn)
      if (this.dom?.tag === 'iframe')
        applyProps(this.container, txn, this, this.props, nativeDOMProps(this, this.dom))
    })
  }

  setDocumentId(id: string) {
    if (id === this.documentId) return
    const index = this.container.ids
    const previous = index.get(this.documentId)
    previous?.delete(this)
    if (!previous?.size) index.delete(this.documentId)
    if (id) {
      let nodes = index.get(id)
      if (!nodes) index.set(id, (nodes = new Set()))
      nodes.add(this)
    }
    this.documentId = id
  }

  syncCSS(txn: Commit) {
    const { dom } = this
    if (!dom) return
    const authored = elementFacts(
      this,
      this.presentation?.kind === 'dialog'
        ? { ...dom.props, open: this.presentation.open }
        : dom.props,
    )
    if (authored.id || this.documentId) this.setDocumentId(authored.id ?? '')
    if (!this.container.nativeCSS) return
    const facts =
      this.presentation?.open === false
        ? {
            ...authored,
            inlineStyle: new Map(
              authored.inlineStyle ?? reactInlineStyle(authored.style),
            ).set('display', { value: 'none', important: true }),
          }
        : authored
    txn.setCssElement(
      this.node,
      dom.tag,
      facts,
      this.appliedCSSFacts,
      false,
      this.svgStyleReference,
    )
    const listen = txn.payload.listen
    this.appliedCSSFacts = facts
    if (listen) this.reactListen = listen
  }

  get currentTime() {
    return this.video?.snapshot?.currentTime ?? 0
  }

  set currentTime(value: number) {
    this.video?.seek(value)
  }

  get duration() {
    return this.video?.snapshot?.duration ?? Number.NaN
  }

  get videoWidth() {
    return this.video?.snapshot?.videoWidth ?? 0
  }

  get videoHeight() {
    return this.video?.snapshot?.videoHeight ?? 0
  }

  get paused() {
    return this.video?.isPaused ?? true
  }

  get ended() {
    return this.video?.snapshot?.ended ?? false
  }

  get seeking() {
    return this.video?.snapshot?.seeking ?? false
  }

  get muted() {
    return this.video?.flag('muted') ?? false
  }

  set muted(value: boolean) {
    this.setVideoFlag('muted', value)
  }

  get loop() {
    return this.video?.flag('loop') ?? false
  }

  set loop(value: boolean) {
    this.setVideoFlag('loop', value)
  }

  get playsInline() {
    return this.video?.flag('playsInline') ?? false
  }

  set playsInline(value: boolean) {
    this.setVideoFlag('playsInline', value)
  }

  private setVideoFlag(name: 'muted' | 'loop' | 'playsInline', value: boolean) {
    if (!this.video?.setFlag(name, !!value) || !this.dom || !this.node) return
    const spec = this.video.configure(this.dom.props)
    this.props = { ...this.props, nativeContainer: spec }
    commitHostMutation(this, () => this.container.pending.add(this))
  }

  play() {
    return (
      this.video?.play() ??
      Promise.reject(new DOMException('Video is unavailable.', 'NotSupportedError'))
    )
  }

  pause() {
    this.video?.pause()
  }

  seedTemplateCSS(props: DOMProps) {
    this.appliedCSSFacts = props
    if (props.id || this.documentId) this.setDocumentId(props.id ?? '')
  }

  refreshUnchangedCSS(prior: DOMProps, next: DOMProps) {
    if (this.appliedCSSFacts === prior) this.appliedCSSFacts = next
  }

  get ownerDocument() {
    return this.container.document
  }

  get parentElement(): PeachInstance | null {
    return domParent(this)
  }

  get children() {
    return new DOMList(this.mounted.filter((child) => child.nodeType !== 3))
  }

  get childElementCount() {
    return this.children.length
  }

  get firstElementChild(): PeachInstance | null {
    return this.children.item(0)
  }

  get lastElementChild(): PeachInstance | null {
    return this.children.item(this.childElementCount - 1)
  }

  get previousElementSibling(): PeachInstance | null {
    return elementSibling(this, -1)
  }

  get nextElementSibling(): PeachInstance | null {
    return elementSibling(this, 1)
  }

  get nodeType() {
    return this.dom?.tag === '#text' ? 3 : this.dom ? 1 : 0
  }

  get nodeName() {
    return this.nodeType === 3 ? '#text' : this.tagName
  }

  get nodeValue() {
    return this.nodeType === 3 ? textOf(this.props.children) : null
  }

  set nodeValue(value: string | null) {
    if (this.nodeType === 3)
      commitHostMutation(this, () => writeText(this, String(value ?? '')))
  }

  get firstChild(): PeachInstance | null {
    return this.mounted[0] ?? null
  }

  get lastChild(): PeachInstance | null {
    return this.mounted.at(-1) ?? null
  }

  get childNodes() {
    return new DOMList(this.mounted)
  }

  get textContent(): string {
    return this.nodeValue ?? this.mounted.map((child) => child.textContent).join('')
  }

  set textContent(value: string | null) {
    if (this.nodeType === 3) {
      this.nodeValue = value
      return
    }
    const text = String(value ?? '')
    commitHostMutation(this, () => {
      this.directText = undefined
      for (let i = this.mounted.length - 1; i >= 0; i--)
        remove(this.container, this, this.mounted[i]!, i)
      if (text) updateDirectText(this, text)
    })
  }

  get parentNode(): PeachInstance | DOMDocument | null {
    return domParent(this) ?? (this.parent ? domDocument : null)
  }

  // as in an html document, only an svg element's tag keeps its case
  get tagName() {
    const tag = this.dom?.tag
    if (tag && tag !== 'svg') return tag.toUpperCase()
    return tag ?? this.props.svgShape?.tag ?? ''
  }

  get width(): number | undefined {
    return this.dom?.tag === 'canvas'
      ? canvasDimension(this.getAttribute('width'), 300)
      : undefined
  }

  set width(value: number) {
    if (this.dom?.tag === 'canvas') {
      const width = value >>> 0
      this.setAttribute('width', width > 0x7fffffff ? 300 : width)
    }
  }

  get height(): number | undefined {
    return this.dom?.tag === 'canvas'
      ? canvasDimension(this.getAttribute('height'), 150)
      : undefined
  }

  set height(value: number) {
    if (this.dom?.tag === 'canvas') {
      const height = value >>> 0
      this.setAttribute('height', height > 0x7fffffff ? 150 : height)
    }
  }

  getContext(kind: string) {
    if (this.dom?.tag !== 'canvas' || String(kind) !== 'webgpu' || !this.node) return null
    this.canvasGPU ??= this.container.core.gpuCanvas?.(this.node, this) ?? undefined
    return this.canvasGPU ?? null
  }

  resetCanvas() {
    if (this.canvasGPU) this.container.core.resetGPUCanvas?.(this.canvasGPU)
  }

  releaseCanvas() {
    if (this.canvasGPU) this.container.core.releaseGPUCanvas?.(this.canvasGPU)
  }

  get rows() {
    const tag = this.dom?.tag ?? ''
    return ['table', 'thead', 'tbody', 'tfoot'].includes(tag)
      ? tableCollection(this, 'rows')
      : this.textareaRows
  }

  get cells() {
    return tableCollection(this, 'cells')
  }

  get tBodies() {
    return tableCollection(this, 'tBodies')
  }

  get tHead(): PeachInstance | null {
    return this.mounted.find((child) => child.dom?.tag === 'thead') ?? null
  }

  get tFoot(): PeachInstance | null {
    return this.mounted.find((child) => child.dom?.tag === 'tfoot') ?? null
  }

  get caption(): PeachInstance | null {
    return this.mounted.find((child) => child.dom?.tag === 'caption') ?? null
  }

  get rowIndex() {
    return tableIndex(this, 'rows', true)
  }

  get sectionRowIndex() {
    return tableIndex(this, 'rows')
  }

  get cellIndex() {
    return tableIndex(this, 'cells')
  }

  get rowSpan() {
    return tableSpan(this, 'rowspan')
  }

  set rowSpan(value: number) {
    this.setAttribute('rowspan', String(tableSpanValue(value, 'rowspan')))
  }

  get colSpan() {
    return tableSpan(this, 'colspan')
  }

  set colSpan(value: number) {
    this.setAttribute('colspan', String(tableSpanValue(value, 'colspan')))
  }

  get textareaRows() {
    const value = Number(this.dom?.props.rows)
    return value >= 1 && value <= 0x7fffffff ? Math.trunc(value) : 2
  }

  get inputMode() {
    const value = this.dom?.props.inputMode?.toLowerCase() ?? ''
    return [
      'none',
      'text',
      'decimal',
      'numeric',
      'tel',
      'search',
      'email',
      'url',
    ].includes(value)
      ? value
      : ''
  }

  get enterKeyHint() {
    const value = this.dom?.props.enterKeyHint?.toLowerCase() ?? ''
    return ['enter', 'done', 'go', 'next', 'previous', 'search', 'send'].includes(value)
      ? value
      : ''
  }

  get autocomplete() {
    return this.dom?.props.autoComplete?.trim().toLowerCase() ?? ''
  }

  get autocapitalize() {
    const value = this.dom?.props.autoCapitalize?.toLowerCase() ?? ''
    if (value === 'off' || value === 'none') return 'none'
    if (value === 'words' || value === 'characters' || !value) return value
    return 'sentences'
  }

  get autocorrect() {
    return this.dom?.props.autoCorrect?.toLowerCase() !== 'off'
  }

  get spellcheck() {
    const value = this.dom?.props.spellCheck
    return value !== false && value !== 'false'
  }

  get readOnly() {
    return !!this.dom?.props.readOnly
  }

  get disabled() {
    return !!this.dom?.props.disabled
  }

  reset() {
    if (this.dom?.tag === 'form') resetForm(this)
  }

  get form(): PeachInstance | null | undefined {
    return isFormControl(this) ? (formOwner(this) ?? null) : undefined
  }

  get elements(): DOMList<PeachInstance> | undefined {
    return this.dom?.tag === 'form' ? new DOMList(formControls(this)) : undefined
  }

  get htmlFor(): string | undefined {
    return this.dom?.tag === 'label' ? (this.getAttribute('for') ?? '') : undefined
  }

  get control(): PeachInstance | null | undefined {
    return this.dom?.tag === 'label' ? (labeledControl(this) ?? null) : undefined
  }

  get labels(): DOMList<PeachInstance> | null | undefined {
    if (!this.dom || !LABELABLE.has(this.dom.tag)) return undefined
    if (this.dom.tag === 'input' && inputType(this.dom.props.type) === 'hidden')
      return null
    return new DOMList(
      [...this.container.nodes.values()]
        .filter((node) => node.dom?.tag === 'label' && labeledControl(node) === this)
        .sort((a, b) =>
          a.compareDocumentPosition(b) & DOCUMENT_POSITION.following ? -1 : 1,
        ),
    )
  }

  requestSubmit(submitter?: PeachInstance) {
    if (this.dom?.tag !== 'form') return
    if (submitter) verifySubmitter(this, submitter)
    submitForm(this, submitter ?? null)
  }

  get willValidate() {
    return willValidate(this)
  }

  get validity() {
    return validity(this)
  }

  get validationMessage() {
    return validationMessage(this)
  }

  setCustomValidity(message: string) {
    setCustomValidity(this, message)
  }

  checkValidity() {
    return validateForm(this)
  }

  reportValidity() {
    return validateForm(this, true)
  }

  get name() {
    return this.getAttribute('name') ?? ''
  }

  get open() {
    return this.details?.open ?? this.presentation?.open ?? !!this.dom?.props.open
  }

  set open(open: boolean) {
    if (this.presentation?.kind === 'dialog') {
      setPresentationOpen(this, !!open)
      return
    }
    if (!this.details || this.details.open === !!open) return
    setDetailsOpen(this, !!open)
    this.container.domControls.add(this)
    flushCoreCommit(this.container)
  }

  refreshObserved() {
    if (this.node === NODE_NONE) return
    commitHostMutation(this, (txn) =>
      txn.observe(this.node, observed(this.props, this.parent, this)),
    )
  }

  showModal() {
    if (this.presentation?.kind !== 'dialog' || this.presentation.open) return
    this.presentation.modal = true
    setPresentationOpen(this, true)
  }

  show() {
    if (this.presentation?.kind !== 'dialog' || this.presentation.open) return
    this.presentation.modal = false
    setPresentationOpen(this, true)
  }

  close(value?: string) {
    if (this.presentation?.kind !== 'dialog' || !this.presentation.open) return
    if (value !== undefined) this.returnValue = String(value)
    setPresentationOpen(this, false)
    queueDialogClose(this)
  }

  requestClose(value?: string) {
    if (
      this.presentation?.kind === 'dialog' &&
      this.presentation.open &&
      !dispatchPresentationEvent(this, 'cancel').defaultPrevented
    )
      this.close(value)
  }

  showPopover(options?: { source?: unknown }) {
    const source = options?.source
    if (source !== undefined && !(source instanceof PeachInstance))
      throw new TypeError('Popover source must be an element')
    if (this.presentation?.kind === 'popover')
      setPresentationOpen(
        this,
        true,
        source?.container === this.container ? source : undefined,
      )
  }

  hidePopover() {
    if (this.presentation?.kind === 'popover') setPresentationOpen(this, false)
  }

  togglePopover(force?: boolean) {
    if (this.presentation?.kind !== 'popover') return false
    setPresentationOpen(this, force ?? !this.presentation.open)
    return this.presentation.open
  }

  addEventListener(...args: Parameters<EventTarget['addEventListener']>) {
    this.hasEventListener = true
    addListener(this, ...args)
    refreshDOMListeners(this, args[0])
  }

  removeEventListener(...args: Parameters<EventTarget['removeEventListener']>) {
    removeEventListenerFrom(this, ...args)
    this.hasEventListener = hasListener(this)
    refreshDOMListeners(this, args[0])
  }

  setPointerCapture(pointerId: number) {
    domPointers(this.container).setCapture(this, pointerId)
  }

  releasePointerCapture(pointerId: number) {
    domPointers(this.container).releaseCapture(this, pointerId)
  }

  hasPointerCapture(pointerId: number) {
    return !!this.container.pointers?.hasCapture(this, pointerId)
  }

  dispatchEvent(event: WebEvent) {
    if (event.eventPhase !== 0)
      throw new Error('InvalidStateError: event is being dispatched')
    event.isTrusted = false
    if (event.type === 'click') dispatchClick(this, event)
    else if (DOM_ROUTE_INDEX.has(event.type)) dispatchRouted(event, this, true)
    else dispatchPath(event, this, isInstance)
    return !event.defaultPrevented
  }

  click() {
    if (!this.dom || domDisabled(this) || clicking.has(this)) return
    clicking.add(this)
    try {
      const event = clickEvent(this, undefined, { pointerId: -1 })
      event.isTrusted = false
      dispatchClick(this, event)
    } finally {
      clicking.delete(this)
    }
  }

  contains(other: PeachInstance | null) {
    for (let node = other; node; node = domParent(node)) if (node === this) return true
    return false
  }

  private selectByQuery(selector: string, query: SelectorQuery) {
    const { core, nodes } = this.container
    // a box without a tag, such as an app's outermost, has no style record to search from
    const untagged =
      !this.dom && (query === SelectorQuery.first || query === SelectorQuery.all)
    return core
      .querySelector(
        untagged ? selectorRoot(this.container) : this.node,
        untagged ? SelectorQuery.all : query,
        String(selector),
        compileDOMSelector,
      )
      .flatMap((handle) => {
        const match = nodes.get(handle)
        return match && (!untagged || this.contains(match)) ? [match] : []
      })
  }

  matches(selector: string) {
    if (selector === ':popover-open')
      return Boolean(this.presentation?.open && this.presentation.kind === 'popover')
    return this.selectByQuery(selector, SelectorQuery.matches).length > 0
  }

  closest(selector: string) {
    return this.selectByQuery(selector, SelectorQuery.closest)[0] ?? null
  }

  querySelector(selector: string) {
    return this.selectByQuery(selector, SelectorQuery.first)[0] ?? null
  }

  querySelectorAll(selector: string) {
    return new DOMList(this.selectByQuery(selector, SelectorQuery.all))
  }

  compareDocumentPosition(other: PeachInstance) {
    if (other === this) return 0
    const path = (node: PeachInstance) => {
      const nodes: Parent[] = []
      for (let at: Parent | null = node; at; at = nodeParent(at)) nodes.unshift(at)
      return nodes
    }
    const mine = path(this)
    const theirs = path(other)
    if (mine[0] !== theirs[0])
      return (
        DOCUMENT_POSITION.disconnected |
        DOCUMENT_POSITION.implementationSpecific |
        DOCUMENT_POSITION.following
      )
    let shared = 0
    while (mine[shared] === theirs[shared]) shared++
    if (shared === mine.length)
      return DOCUMENT_POSITION.containedBy | DOCUMENT_POSITION.following
    if (shared === theirs.length)
      return DOCUMENT_POSITION.contains | DOCUMENT_POSITION.preceding
    const { mounted } = mine[shared - 1]!
    // a portal's content comes after what its host already holds
    const order = (node: Parent | undefined) =>
      node instanceof PeachInstance && mounted.includes(node)
        ? mounted.indexOf(node)
        : mounted.length
    return order(mine[shared]) < order(theirs[shared])
      ? DOCUMENT_POSITION.following
      : DOCUMENT_POSITION.preceding
  }

  focus() {
    const { container } = this
    if (!container.core.focus || !this.node) return
    dispatchFocusChange(
      container,
      container.core.focus(container.surface, this.node, FocusOrigin.script),
    )
  }

  get tabIndex() {
    const { dom } = this
    if (!dom) return -1
    const value = elementFacts(this, dom.props).tabIndex
    const tabIndex = Number.parseInt(String(value), 10)
    if (Number.isFinite(tabIndex)) return tabIndex
    // the IDL default: 0 for the elements HTML makes focusable areas
    const { tag, props } = dom
    return ['button', 'select', 'textarea', 'summary'].includes(tag) ||
      (tag === 'input' && inputType(props.type) !== 'hidden') ||
      (tag === 'a' && !!props.href) ||
      props.contentEditable === true ||
      props.contentEditable === 'true' ||
      props.contentEditable === 'plaintext-only'
      ? 0
      : -1
  }
  set tabIndex(value: number) {
    this.setAttribute('tabindex', value | 0)
  }

  // false under display: none or a closed dialog or popover, which the core does not render
  checkVisibility(options?: CheckVisibilityOptions) {
    const read = (at: PeachInstance, property: string) =>
      this.container.core.computedValue?.(at.node, property) ?? ''
    if (!this.isConnected || read(this, 'display') === 'contents') return false
    for (let at: PeachInstance | null = this; at; at = at.parentElement) {
      if (at.presentation && !at.presentation.open) return false
      if (read(at, 'display') === 'none') return false
      if (
        (options?.checkOpacity || options?.opacityProperty) &&
        read(at, 'opacity') === '0'
      )
        return false
    }
    const visibility = read(this, 'visibility')
    return (
      !(options?.checkVisibilityCSS || options?.visibilityProperty) ||
      (visibility !== 'hidden' && visibility !== 'collapse')
    )
  }

  blur() {
    const { container } = this
    if (!container.core.focus || focusedInstance(container) !== this) return
    dispatchFocusChange(
      container,
      container.core.focus(container.surface, NODE_NONE, FocusOrigin.script),
    )
  }

  animate(
    frames: Keyframe[] | PropertyIndexedKeyframes | null,
    options?: number | KeyframeAnimationOptions,
  ) {
    return animateElement(this, frames, options)
  }

  getAnimations(options?: { subtree?: boolean }): (ElementAnimation | ScriptAnimation)[] {
    const own = effectTimes(this).map((times) => elementAnimation(this, times))
    const all = [...own, ...elementAnimations(this)]
    if (!options?.subtree) return all
    return [...all, ...this.mounted.flatMap((child) => child.getAnimations(options))]
  }
}

class TextFieldInstance extends PeachInstance {
  get value(): string {
    if (isFileInput(this)) {
      const first = chosenFiles(this).item(0)
      return first ? `C:\\fakepath\\${first.name}` : ''
    }
    return domInputValue(this)
  }

  set value(next: unknown) {
    if (isFileInput(this)) {
      if (String(next) !== '')
        throw new DOMException(
          'This input element accepts a filename, which may only be programmatically set to the empty string.',
          'InvalidStateError',
        )
      setChosenFiles(this, new FileList([]))
    } else if (!isCheckable(inputType(this.dom?.props.type)))
      writeDOMInput(this, String(next), () => configureDOMInput(this))
  }

  get defaultValue() {
    return domInputDefaultValue(this)
  }

  get maxLength() {
    return domInputLength(this.dom?.props.maxLength)
  }

  get minLength() {
    return domInputLength(this.dom?.props.minLength)
  }

  get selectionStart() {
    return domInputSelection(this)?.start ?? null
  }

  set selectionStart(start: number | null) {
    const selection = domInputSelection(this)
    const offset = (start ?? 0) >>> 0
    this.setSelectionRange(
      offset,
      Math.max(offset, selection?.end ?? 0),
      selection?.direction,
    )
  }

  get selectionEnd() {
    return domInputSelection(this)?.end ?? null
  }

  set selectionEnd(end: number | null) {
    const selection = domInputSelection(this)
    this.setSelectionRange(selection?.start ?? 0, end ?? 0, selection?.direction)
  }

  get selectionDirection() {
    return domInputSelection(this)?.direction ?? null
  }

  set selectionDirection(direction: string | null) {
    const selection = domInputSelection(this)
    this.setSelectionRange(
      selection?.start ?? 0,
      selection?.end ?? 0,
      direction ?? undefined,
    )
  }

  setSelectionRange(start: number, end: number, direction?: string) {
    if (!reviseDOMInputSelection(this, start, end, direction)) return
    const { container } = this
    if (container.txn) container.domControls.add(this)
    else configureDOMInput(this)
  }

  select() {
    if (!domInputSelection(this)) return
    this.setSelectionRange(0, this.value.length)
    this.focus()
  }

  setRangeText(value: string, start?: number, end?: number, mode?: SelectionMode) {
    replaceDOMText(this, value, start, end, mode)
    markDOMInputSelection(this)
    const { container } = this
    if (container.txn) container.domControls.add(this)
    else configureDOMInput(this)
  }
}

class InputInstance extends TextFieldInstance {
  get checked(): boolean {
    return domInputChecked(this)
  }

  set checked(next: unknown) {
    if (isCheckable(inputType(this.dom?.props.type))) writeChecked(this, !!next)
  }

  get indeterminate() {
    return indeterminate.has(this)
  }

  // a script-only state, shown through :indeterminate
  set indeterminate(next: unknown) {
    if (!!next === indeterminate.has(this)) return
    if (next) indeterminate.add(this)
    else indeterminate.delete(this)
    const { container } = this
    if (container.nativeCSS && this.node)
      container.core.cssState?.(
        container.surface,
        this.node,
        next ? INDETERMINATE : 0,
        next ? 0 : INDETERMINATE,
      )
  }

  get defaultChecked() {
    const props = this.dom?.props
    return !!(props?.defaultChecked ?? props?.checked)
  }

  get files() {
    return isFileInput(this) ? chosenFiles(this) : null
  }

  set files(files: FileList | null) {
    if (isFileInput(this) && files instanceof FileList) setChosenFiles(this, files)
  }

  showPicker() {
    if (isFileInput(this) && !domDisabled(this)) openFilePicker(this)
  }
}

class SelectInstance extends PeachInstance {
  get value() {
    return domSelectValue(this)
  }

  set value(next: unknown) {
    const key = String(next)
    writeDOMSelect(
      this,
      this.options.find((option) => domOptionValue(option) === key) ?? 'none',
      () => dispatchDOMValue(this),
    )
  }

  get options() {
    return domSelectOptions(this)
  }

  get selectedIndex() {
    return domSelectedIndex(this)
  }

  set selectedIndex(index: number) {
    writeDOMSelect(this, this.options[index] ?? 'none', () => dispatchDOMValue(this))
  }
}

class OptionInstance extends PeachInstance {
  get value() {
    return domOptionValue(this)
  }

  // an option's place in its select, and whether it is the chosen one
  get index(): number {
    const select = optionSelect(this)
    return select ? domSelectOptions(select).indexOf(this) : 0
  }

  get selected() {
    const select = optionSelect(this)
    return !!select && domOptionSelected(select, this)
  }

  set selected(next: boolean) {
    const select = optionSelect(this)
    if (!select) return
    const chosen = domOptionSelected(select, this)
    if (next && !chosen) writeDOMSelect(select, this, () => dispatchDOMValue(select))
    else if (!next && chosen)
      writeDOMSelect(select, 'default', () => dispatchDOMValue(select))
  }
}

class ProgressInstance extends PeachInstance {
  get value() {
    return domProgress(this).value
  }

  get position() {
    const progress = domProgress(this)
    return progress.indeterminate ? -1 : progress.value / progress.max
  }
}

class AttributeValueInstance extends PeachInstance {
  get value(): string | number {
    const value = this.getAttribute('value') ?? ''
    if (this.dom?.tag === 'li') return parseInt(value, 10) || 0
    if (this.dom?.tag === 'meter') {
      const min = Number(this.getAttribute('min')) || 0
      const max = Number(this.getAttribute('max') ?? 1)
      return Math.max(min, Math.min(Number.isFinite(max) ? max : 1, Number(value) || 0))
    }
    return value
  }

  set value(next: unknown) {
    this.setAttribute('value', String(next))
  }
}

class OutputInstance extends PeachInstance {
  private initial?: string

  get defaultValue() {
    return this.initial ?? this.textContent
  }

  get value() {
    return this.textContent
  }

  set value(next: unknown) {
    this.initial ??= this.textContent
    this.textContent = String(next)
  }
}

// tag-specific members belong on the prototype so feature tests work without
// defining properties on every node.
const elementClasses = new Map<string, typeof PeachInstance>([
  ['input', InputInstance],
  ['textarea', TextFieldInstance],
  ['select', SelectInstance],
  ['option', OptionInstance],
  ['progress', ProgressInstance],
  ['button', AttributeValueInstance],
  ['data', AttributeValueInstance],
  ['li', AttributeValueInstance],
  ['meter', AttributeValueInstance],
  ['param', AttributeValueInstance],
  ['output', OutputInstance],
])

type EventHandler = (this: PeachInstance, event: WebEvent) => unknown
const handlers = new WeakMap<PeachInstance, Map<string, EventHandler>>()

// replacing an event handler preserves its place among the other listeners
function runHandler(this: PeachInstance, event: WebEvent) {
  if (handlers.get(this)?.get(event.type)?.call(this, event) === false)
    event.preventDefault()
}

for (const name of Object.keys(REACT_PROPS)) {
  const type = name === 'focusin' ? 'focus' : name === 'focusout' ? 'blur' : name
  Object.defineProperty(PeachInstance.prototype, `on${type}`, {
    configurable: true,
    enumerable: true,
    get(this: PeachInstance) {
      return handlers.get(this)?.get(type) ?? null
    },
    set(this: PeachInstance, handler: EventHandler | null) {
      let own = handlers.get(this)
      if (typeof handler === 'function') {
        if (!own) handlers.set(this, (own = new Map()))
        if (!own.has(type)) this.addEventListener(type, runHandler)
        own.set(type, handler)
      } else if (own?.delete(type)) this.removeEventListener(type, runHandler)
    },
  })
}

// elements whose click() is running, which a nested click() skips
const clicking = new WeakSet<PeachInstance>()

const DOCUMENT_POSITION = {
  disconnected: 1,
  preceding: 2,
  following: 4,
  contains: 8,
  containedBy: 16,
  implementationSpecific: 32,
}

function parentInstance(node: Parent) {
  return node instanceof PeachInstance ? node.parent : null
}

// a portal's content sits in its host, while its events go to its React parent
function domParent(node: PeachInstance): PeachInstance | null {
  if (node.placedPortalTarget) return node.placedPortalTarget
  return node.parent instanceof PeachInstance ? node.parent : null
}

function elementSibling(node: PeachInstance, step: 1 | -1) {
  const siblings = domParent(node)?.mounted ?? []
  let at = siblings.indexOf(node)
  if (at < 0) return null
  do at += step
  while (siblings[at]?.nodeType === 3)
  return siblings[at] ?? null
}

const nodeParent = (node: Parent) =>
  node instanceof PeachInstance ? (domParent(node) ?? node.parent) : null

const NO_FOCUS_RECORD = [0, 0] as const
const NATIVE_FIELD_RECORD = [
  FocusFlag.focusable | FocusFlag.typed | FocusFlag.native,
  0,
] as const

const KEY_TYPES: ReadonlySet<string> = new Set(['keydown', 'keyup'])

const listensForKeys = (instance: PeachInstance) =>
  !!(instance.reactListen.other & ReactListenOther.keys) ||
  listensFor(instance, KEY_TYPES)

// element_accessibility.h: the accessibility facts only the host knows
const HostState = {
  nativeControl: 1 << 16,
  layerHidden: 1 << 18,
} as const

// tells the core what only the host knows about an element; the core adds it
// to what it derives from the element record
function syncHostState(txn: Commit, instance: PeachInstance) {
  if (!instance.dom || instance.dom.tag === '#text' || !instance.container.nativeCSS)
    return
  const state =
    hostFocusFlags(instance) |
    (instance.nativeControl ? HostState.nativeControl : 0) |
    (instance.topLayerHidden ? HostState.layerHidden : 0)
  if (state !== instance.hostStateSent) {
    instance.hostStateSent = state
    txn.appendCss(instance.node, txn.payload.state(state))
  }
  // presented content carries the key listening of the React ancestors its
  // events still reach
  const keys = listensForKeys(instance)
  if (keys === instance.keysSent) return
  instance.keysSent = keys
  if (!instance.presentation)
    for (const content of instance.container.presentationAnchors.values())
      if (content.node !== NODE_NONE) syncHostState(txn, content)
}

// the focus flags only the host knows, which the core adds to those it
// derives from the element (element_state.h): an open or closed dialog or
// popover, and key listeners added through the element or its React ancestors
function hostFocusFlags(instance: PeachInstance) {
  const presentation = instance.presentation
  let flags = listensFor(instance, KEY_TYPES) ? FocusFlag.keys : 0
  if (!presentation) return flags
  // a closed dialog or popover is not rendered
  if (!presentation.open) flags |= FocusFlag.inert
  if (ancestors(instance).some(listensForKeys)) flags |= FocusFlag.keys
  if (presentation.kind === 'dialog' && presentation.open && presentation.modal)
    flags |= FocusFlag.modal | FocusFlag.closable
  if (
    presentation.kind === 'popover' &&
    presentation.open &&
    instance.dom?.props.popover !== 'manual'
  )
    flags |= FocusFlag.closable
  return flags
}

function ancestors(instance: PeachInstance) {
  const out: PeachInstance[] = []
  for (let node = instance.parent; node instanceof PeachInstance; node = node.parent)
    out.push(node)
  return out
}

function syncFocusRecord(txn: Commit, instance: PeachInstance) {
  if (
    instance.dom ||
    (!instance.props.nativeField &&
      !instance.props.focusInert &&
      !instance.props.pressKeepsFocus &&
      !instance.focusRecord)
  )
    return
  const record = instance.props.nativeField ? NATIVE_FIELD_RECORD : NO_FOCUS_RECORD
  const [flags, tabIndex] = record
  const next =
    flags |
    (instance.props.focusInert ? FocusFlag.inert : 0) |
    (instance.props.pressKeepsFocus ? FocusFlag.pressKeeps : 0)
  const prior = instance.focusRecord ?? NO_FOCUS_RECORD
  if (prior[0] === next && prior[1] === tabIndex) return
  instance.focusRecord = [next, tabIndex]
  txn.setFocus(instance.node, next, tabIndex)
}

function focusedInstance(container: Container) {
  const node = container.core.focused?.(container.surface).node
  return node ? container.nodes.get(node) : undefined
}

// blur then focus, each with its focusout and focusin, as Chromium orders them
// react-dom turns its listeners off from prepareForCommit to resetAfterCommit, so
// focus that script moves in a layout effect's cleanup reaches no React handler
function dispatchFocusChange(
  container: Container,
  change: PeachFocusChange,
  react = !container.committing,
) {
  if (change.previous === change.next) return
  if (container.coreCommitting) {
    container.focusChanges.push(change)
    return
  }
  for (const listener of container.focusListeners) listener()
  // a native field reports its own focus and blur through its host events
  const domNode = (node: PeachNode) => {
    const instance = container.nodes.get(node)
    return instance?.dom ? instance : null
  }
  const previous = domNode(change.previous)
  const next = domNode(change.next)
  if (previous) updateDOMInputFocus(previous)
  if (next) updateDOMInputFocus(next)
  if (previous) dispatchFocus('blur', previous, next, react)
  if (next && container.core.focused?.(container.surface).node === change.next)
    dispatchFocus('focus', next, previous, react)
}

const UNTYPED_INPUTS = new Set([
  'checkbox',
  'radio',
  'button',
  'submit',
  'reset',
  'image',
  'file',
  'color',
  'range',
  'hidden',
])

// an element taking typed input shows focus whatever the modality
function typedInput({ dom }: PeachInstance) {
  if (!dom) return false
  if (dom.tag === 'textarea') return true
  if (dom.tag === 'input') return !UNTYPED_INPUTS.has(String(dom.props.type ?? 'text'))
  return dom.props.contentEditable === true || dom.props.contentEditable === 'true'
}

function configureDOMInput(instance: PeachInstance) {
  commitDOMInput(
    instance,
    () => {
      if (inputType(instance.dom?.props.type) === 'checkbox')
        runDiscreteSync(() => dispatchDOMClick(instance))
      else dispatchDOMValue(instance)
    },
    (focused) => nativeFieldFocus(instance, focused),
    () => {
      runDiscreteSync(() => {
        dispatchDOMEvent(
          domEvent('select', instance, undefined, false),
          (props, capture) => (capture ? props.onSelectCapture : props.onSelect),
        )
      })
    },
    () => {
      const key = {
        key: 'Enter',
        code: 'Enter',
        shiftKey: false,
        ctrlKey: false,
        altKey: false,
        metaKey: false,
        repeat: false,
        isComposing: false,
      }
      const { container, node } = instance
      runDiscreteSync(() => {
        if (
          !dispatchKey(container, node, { ...key, type: 'keydown' }) &&
          instance.dom?.tag === 'input'
        )
          submitFromField(instance)
        dispatchKey(container, node, { ...key, type: 'keyup' })
      })
    },
    (items) => {
      const event = asDOMEvent(
        new WebClipboardEvent('paste', {
          bubbles: true,
          composed: true,
          cancelable: true,
          clipboardData: nativeClipboardData(items),
        }),
        'paste',
        instance,
      )
      event.isTrusted = true
      runDiscreteSync(() => {
        dispatchDOMEvent(event)
      })
      return event.defaultPrevented
    },
  )
}

// a field whose host owns its focus shows the core's focus
function updateDOMInputFocus(instance: PeachInstance) {
  if (!reviseDOMInputFocus(instance)) return
  const { container } = instance
  if (container.txn) container.domControls.add(instance)
  else configureDOMInput(instance)
}

// a field's own focus or blur moves the core's focus
function nativeFieldFocus(instance: PeachInstance, focused: boolean) {
  const { container } = instance
  if (!container.core.focus) return
  if (!focused && focusedInstance(container) !== instance) return
  const change = container.core.focus(
    container.surface,
    focused ? instance.node : NODE_NONE,
    FocusOrigin.native,
  )
  if (!container.core.setFocusClient) dispatchFocusChange(container, change)
}

// assistive tech steps a slider the page draws with the arrow key toward its end, as in WebKit
function dispatchDOMStep(instance: PeachInstance, forward: boolean) {
  const vertical = instance.getAttribute('aria-orientation')?.toLowerCase() === 'vertical'
  const { container, node } = instance
  const rtl = container.core.computedValue?.(node, 'direction') === 'rtl'
  const key = vertical
    ? forward
      ? 'ArrowUp'
      : 'ArrowDown'
    : forward !== rtl
      ? 'ArrowRight'
      : 'ArrowLeft'
  const press = {
    key,
    code: key,
    shiftKey: false,
    ctrlKey: false,
    altKey: false,
    metaKey: false,
    repeat: false,
    isComposing: false,
  }
  dispatchKey(container, node, { ...press, type: 'keydown' })
  dispatchKey(container, node, { ...press, type: 'keyup' })
}

// a key the core routed here because its path listens; returns whether the app prevented it
function dispatchKey(container: Container, target: PeachNode, input: PeachHostKey) {
  const instance = container.nodes.get(target)
  // with nothing focused the root listens for window and document
  if (!instance && target !== container.root.node) return false
  const side = /^(?:Shift|Control|Alt|Meta)(Left|Right)$/.exec(input.code)?.[1]
  const event = new WebKeyboardEvent(input.type, {
    ...input,
    bubbles: true,
    cancelable: true,
    composed: true,
    location: input.code.startsWith('Numpad')
      ? 3
      : side === 'Left'
        ? 1
        : side === 'Right'
          ? 2
          : 0,
  })
  event.isTrusted = true
  if (!instance) {
    dispatchOuter(event, domDocument)
    return event.defaultPrevented
  }
  dispatchDOMEvent(asDOMEvent(event, input.type, instance), (props, capture) =>
    input.type === 'keydown'
      ? capture
        ? props.onKeyDownCapture
        : props.onKeyDown
      : capture
        ? props.onKeyUpCapture
        : props.onKeyUp,
  )
  return event.defaultPrevented
}

function attachFocusClient(container: Container) {
  container.core.setFocusClient?.({
    // as in react-dom, focus, keys and the clicks they activate are discrete events
    focus: (change) =>
      runWithDiscreteEventPriority(() => dispatchFocusChange(container, change)),
    key: (target, key) =>
      runWithDiscreteEventPriority(() => dispatchKey(container, target, key)),
    text(target, before, kind, data) {
      const instance = container.nodes.get(target)
      if (!instance) return false
      const composition = compositionEvents[kind - textEditTypes.length]
      if (composition) {
        const reconcile = composition === 'compositionend'
        const previousSpec = reconcile ? lastDOMInputSpec(instance) : undefined
        const event = asDOMEvent(
          new WebCompositionEvent(composition, {
            bubbles: true,
            composed: true,
            cancelable: true,
            data: data ?? '',
          }),
          composition,
          instance,
        )
        event.isTrusted = true
        if (reconcile) runDiscreteSync(() => dispatchDOMEvent(event))
        else dispatchDOMEvent(event)
        if (
          reconcile &&
          container.nodes.get(target) === instance &&
          lastDOMInputSpec(instance) === previousSpec
        ) {
          markDOMInputSelection(instance)
          configureDOMInput(instance)
        }
        return false
      }
      const inputType = textEditTypes[kind]
      if (!inputType) return false
      const composing = inputType === 'insertCompositionText'
      const reconcileEdit = !before && !composing
      const previousSpec = reconcileEdit ? lastDOMInputSpec(instance) : undefined
      const type = before ? 'beforeinput' : 'input'
      const event = asDOMEvent(
        new WebInputEvent(type, {
          bubbles: true,
          composed: true,
          cancelable: before && !composing,
          isComposing: composing,
          inputType,
          data: composing ? (data ?? '') : data,
        }),
        type,
        instance,
      )
      event.isTrusted = true
      runDiscreteSync(() => {
        dispatchDOMEvent(event)
        if (!before)
          runWithInput(() =>
            dispatchReactPhases(domEvent('change', instance, undefined, false), [
              instance,
              ...ancestors(instance).filter((node) => node.dom),
            ]),
          )
      })
      // a synchronous commit may have already reconciled the native field.
      if (
        reconcileEdit &&
        container.nodes.get(target) === instance &&
        lastDOMInputSpec(instance) === previousSpec
      ) {
        markDOMInputSelection(instance)
        configureDOMInput(instance)
      }
      return event.defaultPrevented
    },
    activate(target) {
      const instance = container.nodes.get(target)
      if (!instance) return
      if (
        instance.dom?.tag === 'input' &&
        isTextInput(inputType(instance.dom.props.type))
      )
        submitFromField(instance)
      else runWithDiscreteEventPriority(() => dispatchDOMClick(instance))
    },
    close(target) {
      const instance = container.nodes.get(target)
      if (!instance) return
      runDiscreteSync(() => {
        if (instance.presentation?.kind === 'popover') instance.hidePopover()
        else instance.requestClose()
      })
    },
  })
}

let lastTypedInput: WeakRef<PeachInstance> | undefined

export function focusedDOMInput() {
  const target = lastTypedInput?.deref()
  if (
    target?.isConnected &&
    focusedInstance(target.container) === target &&
    typedInput(target) &&
    !target.readOnly &&
    !target.disabled &&
    target.dom?.props.inputMode !== 'none'
  ) {
    return target
  }
}

// focus or blur at the target, then focusin or focusout bubbling, as Chromium
// sends them; React runs onFocus and onBlur from the second, typed focus and blur
function dispatchFocus(
  type: 'focus' | 'blur',
  target: PeachInstance,
  relatedTarget: PeachInstance | null,
  react: boolean,
) {
  if (type === 'focus' && typedInput(target)) lastTypedInput = new WeakRef(target)
  const focusEvent = (name: DOMFocusEvent['type'], bubbles: boolean): DOMFocusEvent =>
    Object.assign(domEvent(name, target, undefined, false, bubbles), { relatedTarget })
  dispatchDOMEvent(focusEvent(type, false), null)
  const outer = type === 'focus' ? 'focusin' : 'focusout'
  dispatchDOMEvent(
    focusEvent(outer, true),
    react
      ? (props, capture) => {
          const handler =
            type === 'focus'
              ? capture
                ? props.onFocusCapture
                : props.onFocus
              : capture
                ? props.onBlurCapture
                : props.onBlur
          return (
            handler &&
            ((event) => {
              event.type = type
              try {
                handler(event)
              } finally {
                event.type = outer
              }
            })
          )
        }
      : null,
  )
}

// the part of the web Animation an element's running transitions and
// animations expose
type ElementAnimation = {
  effect: { getComputedTiming(): { endTime: number } }
  finished: Promise<ElementAnimation>
}

// `id` stays the effect's own while it runs, and `left` is -1 while it is paused
type EffectTimes = {
  readonly id: number
  readonly endTime: number
  readonly left: number
}

function effectTimes({ container, node }: PeachInstance): readonly EffectTimes[] {
  const times = container.core.animationTimes?.(node) ?? []
  return Array.from({ length: times.length / 3 }, (_, at) => ({
    id: times[at * 3],
    endTime: times[at * 3 + 1],
    left: times[at * 3 + 2],
  }))
}

function elementAnimation(element: PeachInstance, { id, endTime, left }: EffectTimes) {
  const animation: ElementAnimation = {
    effect: { getComputedTiming: () => ({ endTime }) },
    finished: new Promise((resolve) => {
      const wait = (time: number) => {
        if (time >= 0 && Number.isFinite(time)) setTimeout(check, time)
      }
      // an effect runs from its first picture, so it can end later than it said before that
      const check = () => {
        const now = effectTimes(element).find((times) => times.id === id)
        if (now && now.left > 0) wait(now.left)
        else resolve(animation)
      }
      wait(left)
    }),
  }
  return animation
}

export type PeachAccessibleNode = {
  node: PeachNode
  // the nearest accessible ancestor
  parent?: PeachNode
  accessibility?: AccessibilityProps
  details?: AccessibilityDetails
  text?: string
  interactive: boolean
}

export type PeachTreeNode = {
  node: PeachNode
  observe: number
  children: readonly PeachTreeNode[]
}

export type PeachRoot = {
  readonly commits: number
  readonly document: PeachDocument
  readonly activeElement: PeachInstance | null
  shareUrgentWork?(state: Uint8Array): void
  getNode(node: PeachNode): PeachInstance | undefined
  subscribeFocus(listener: () => void): () => void
  render(element: ReactNode): void
  hasContent(): boolean
  snapshot(): { children: readonly PeachTreeNode[] }
  accessibility(resolveDetails?: boolean): PeachAccessibleNode[]
  // the core's drained events to the handlers of the nodes they name
  dispatch(
    events: readonly PeachEvent[],
    work?: readonly [boolean, boolean],
    stage?: 'events' | 'finish',
  ): void
  unmount(): void
}

type Parent = {
  node: PeachNode
  mounted: PeachInstance[]
  // a dialog or popover among the children has to follow their order
  presents?: boolean
}

// a portal host from the render can be removed earlier in the same commit.
function livePortalTarget(target: PeachInstance | undefined) {
  return target?.node ? target : undefined
}

type Container = {
  core: PeachCore & PeachHtmlGeometry
  document?: PeachDocument
  stylesheetDirty?: boolean
  nativeCSS?: {
    dirtySheets?: Set<PeachInstance>
    registeredSheets?: readonly NativeStylesheet[]
    releaseStylesheets?: () => void
    sheets: Map<
      PeachInstance | string,
      {
        id: number
        index: number
        source: NativeStylesheet['source']
        completeRules?: boolean
      }
    >
    nextSheet: number
    nextVectorStyle: number
    body?: ElementFacts
    documentBody?: ElementFacts
    adoptHtml?: () => void
  }
  commits: number
  committing: boolean
  rootKeys?: boolean
  profilerCommitStart?: number
  oneProfilerCommit?: ProfilerCommitTiming
  scrolling?: Set<PeachNode>
  // the core's own DOM gestures share their ids, so they are keyed by node
  gesturing?: Set<PeachRecognizer | string>
  handlingInteraction?: boolean
  fiberRoot?: { current?: InspectableFiber | null }
  unmounting: boolean
  retained: Map<PeachInstance, () => void>
  detachedRetirements?: Array<(limit: number) => boolean>
  surface: PeachSurface
  txn: Commit | null
  spareTxn?: Commit
  root: Parent
  blockRoot: boolean
  documentRoot: boolean
  nodes: Map<PeachNode, PeachInstance>
  nativeTapTarget?(
    owner: PeachInstance,
    hit: PeachNode,
    x: number,
    y: number,
  ): PeachInstance | undefined
  ids: Map<string, Set<PeachInstance>>
  // resources whose client references end once the commit holds them
  resources: Map<string, PeachResource>
  pending: Set<PeachInstance>
  domControls: Set<PeachInstance>
  // parents whose children changed around a dialog or popover
  presenters: Set<Parent>
  // routes sent with nodes the commit has yet to name
  unnamedRoutes: NonNullable<PeachInstance['domRouteSent']>[]
  // the changes of state a batch holds back for one transaction
  stateChanges?: DOMStateChange[]
  // focus changes the core made during a commit, dispatched once its handles resolve
  coreCommitting: boolean
  // the layout effects of the last commit that created elements have run
  seen: boolean
  focusChanges: PeachFocusChange[]
  focusListeners: Set<() => void>
  dirtyVectors: Set<PeachInstance>
  // container host types whose record their props or children changed
  dirtyContainerHosts: Set<PeachInstance>
  // each mounted presentation's anchor and the content it presents
  presentationAnchors: Map<PeachInstance, PeachInstance>
  pointers?: DOMPointers<PeachInstance>
  hover?: PeachRecognizer
}

// a Text whose children are all strings carries them as its own text; any
// element child makes each string a raw text instance, as React Native does
const primitive = (child: unknown): child is string | number =>
  typeof child === 'string' || typeof child === 'number'
const ownText = (children: unknown): boolean =>
  Array.isArray(children)
    ? children.every(primitive)
    : children == null || primitive(children) || isValue(children)
const textOf = (children: unknown): string =>
  !ownText(children) || isValue(children)
    ? ''
    : Array.isArray(children)
      ? children.join('')
      : children == null
        ? ''
        : String(children)

const observed = (props: Props, parent: Parent | null, instance: PeachInstance) =>
  (props.observe ?? 0) |
  resizeObserve(instance) |
  (props.onFrame || (parent instanceof PeachInstance && parent.props.onChildFrame)
    ? Observe.frame
    : 0) |
  (props.onTouch ? Observe.touch : 0) |
  (props.onScroll || (props.scroll && listensFor(instance, SCROLL_TYPES))
    ? Observe.scroll
    : 0)

function transaction(container: Container): Commit {
  if (!container.txn) {
    container.txn = container.spareTxn ?? new Commit(container.core, container.surface)
    container.spareTxn = undefined
    container.txn.reset()
    if (container.seen) {
      container.seen = false
      container.txn.seen()
    }
  }
  return container.txn
}

export function commitHostMutation(
  instance: PeachInstance,
  mutate: (txn: Commit) => void,
) {
  const { container } = instance
  mutate(transaction(container))
  if (!container.committing) flushCoreCommit(container)
}

function staticStyle(entries: readonly ValueStyleEntry[] = []): readonly StyleEntry[] {
  if (entries.every((entry): entry is StyleEntry => !isStyleBinding(entry)))
    return entries
  const bound = new Set(entries.filter(isStyleBinding).map(styleBindingField))
  return entries.filter(
    (entry): entry is StyleEntry =>
      !isStyleBinding(entry) &&
      (!bound.has(entry.field) ||
        ((entry.field === FILTER_FIELD || entry.field === BACKDROP_FILTER_FIELD) &&
          entry.text?.startsWith('@') === true)),
  )
}
function reconcileRnStyleSources(
  instance: PeachInstance,
  sources?: readonly Value<unknown>[],
) {
  const active = instance.rnStyleSources
  if (active) {
    for (const [source, unsubscribe] of active) {
      if (sources?.includes(source)) continue
      unsubscribe()
      active.delete(source)
    }
  }
  if (!sources?.length) return
  const map = (instance.rnStyleSources ??= new Map())
  for (const source of sources) {
    if (map.has(source)) continue
    map.set(
      source,
      source.subscribe(() => {
        if (instance.node === NODE_NONE) return
        commitHostMutation(instance, (txn) => {
          syncRnStyle(instance.container, txn, instance, instance.props)
          const released = detachChangedValueBindings(instance, instance.props)
          restoreStyleBindings(instance, txn, released)
          instance.container.pending.add(instance)
        })
      }),
    )
  }
}

function syncRnStyle(
  container: Container,
  txn: Commit,
  instance: PeachInstance,
  props: Props,
) {
  if (!container.nativeCSS) return
  const hiddenDisplay = instance.disclosureHidden
    ? 'none'
    : instance.offscreen
      ? typeof props.hiddenDisplay === 'string'
        ? props.hiddenDisplay
        : props.hiddenDisplay
          ? (STYLE_SCHEMA.display.members[props.hiddenDisplay.value[0]] ?? 'none')
          : 'none'
      : undefined
  const detachPointerEvents = !!props.detachPointerEvents && instance.isWindowDetached()
  const resolved = resolveRnStyle(
    props.rnStyle,
    props.styleBindings,
    hiddenDisplay !== undefined || detachPointerEvents
      ? { hiddenDisplay, detachPointerEvents }
      : undefined,
  )
  instance.rnStyleBindings = resolved.bindings
  reconcileRnStyleSources(instance, resolved.sources)
  instance.setRnStyle(txn, resolved.declarations)
}

function desiredBindings(props: Props, extra?: readonly StyleBinding[]) {
  let result:
    | Map<number, { source: Value<unknown>; unit: StyleEntry['unit'] | undefined }>
    | undefined
  if (isValue(props.children))
    (result ??= new Map()).set(0, { source: props.children, unit: undefined })
  if (props.style)
    for (const entry of props.style)
      if (isStyleBinding(entry))
        (result ??= new Map()).set(entry.field, {
          source: entry.live,
          unit: entry.unit ?? StyleUnit.number,
        })
  if (extra)
    for (const entry of extra)
      (result ??= new Map()).set(entry.field, {
        source: entry.live,
        unit: entry.unit ?? StyleUnit.number,
      })
  return result
}
function detachChangedValueBindings(instance: PeachInstance, props: Props) {
  const current = instance.valueBindings
  if (!current?.size) return
  const desired = desiredBindings(props, instance.rnStyleBindings ?? props.styleBindings)
  let released: Set<number> | undefined
  for (const [field, binding] of current) {
    const next = desired?.get(field)
    if (next?.source === binding.source && next.unit === binding.unit) continue
    binding.detach()
    current.delete(field)
    const written = next ? undefined : writtenStyleField(field)
    if (
      written !== undefined &&
      !desired?.has(written) &&
      (written !== DISPLAY.field || (!instance.offscreen && !instance.disclosureHidden))
    )
      (released ??= new Set()).add(written)
  }
  return released
}

function styleEntry(entry: {
  field: number
  unit: number
  value: readonly [number, number, number, number]
  text?: string
}): StyleEntry | undefined {
  for (const unit of Object.values(StyleUnit)) {
    if (unit === entry.unit)
      return { field: entry.field, unit, value: entry.value, text: entry.text }
  }
  for (const unit of Object.values(TransformUnit)) {
    if (unit === entry.unit)
      return { field: entry.field, unit, value: entry.value, text: entry.text }
  }
}

function restoreStyleBindings(
  instance: PeachInstance,
  txn: Commit,
  released: Set<number> | undefined,
  authored?: readonly StyleEntry[],
) {
  if (!released?.size) return
  // a live binding writes directly to the node. its authored or cascaded
  // value is unchanged, so the core's diff won't write that field on detach.
  const computed =
    authored === undefined
      ? instance.container.core.computedStyle?.(instance.node)
      : undefined
  const restore = authored
    ? authored.filter(({ field }) => released.has(field))
    : computed
      ? readStyleFields(computed, released).flatMap((entry) => {
          const next = styleEntry(entry)
          return next ? [next] : []
        })
      : []
  for (const { field } of restore) released.delete(field)
  for (const field of released)
    restore.push({ field, unit: StyleUnit.unset, value: [0, 0, 0, 0] })
  txn.setStyle(instance.node, styleRecord(restore))
}

function reconcileValueBindings(instance: PeachInstance, beginBatch: () => void) {
  const desired = desiredBindings(
    instance.props,
    instance.rnStyleBindings ?? instance.props.styleBindings,
  )
  if (instance.offscreen) desired?.delete(DISPLAY.field)
  if (!desired?.size) return
  const bindings = (instance.valueBindings ??= new Map())
  for (const [field, { source, unit }] of desired) {
    if (bindings.has(field)) continue
    beginBatch()
    const detach =
      field === 0
        ? bindText(instance.container.core, instance.node, source)
        : bindStyleValue(instance.container.core, instance.node, {
            field,
            live: source,
            unit,
          })
    bindings.set(field, { source, unit, detach })
  }
}

function sameScrollProps(next: ScrollProps, previous?: ScrollProps): boolean {
  if (next === previous) return true
  if (
    !previous ||
    next.flags !== previous.flags ||
    next.alwaysBounce !== previous.alwaysBounce ||
    next.deceleration !== previous.deceleration ||
    next.decelerationRate !== previous.decelerationRate ||
    next.snapInterval !== previous.snapInterval ||
    next.snapAlignment !== previous.snapAlignment ||
    next.contentOffset?.x !== previous.contentOffset?.x ||
    next.contentOffset?.y !== previous.contentOffset?.y ||
    next.refreshBaseTopInset !== previous.refreshBaseTopInset ||
    next.refreshProgressViewOffset !== previous.refreshProgressViewOffset ||
    next.snapOffsets.length !== previous.snapOffsets.length
  )
    return false

  if (next.snapOffsets !== previous.snapOffsets)
    for (let index = 0; index < next.snapOffsets.length; index++)
      if (next.snapOffsets[index] !== previous.snapOffsets[index]) return false

  const inset = next.adjustedInset
  const before = previous.adjustedInset
  return (
    inset === before ||
    (!!inset &&
      !!before &&
      inset.top === before.top &&
      inset.left === before.left &&
      inset.bottom === before.bottom &&
      inset.right === before.right)
  )
}

function sameNativeHostProps(
  kind: NodeKind,
  previous: Record<string, unknown>,
  next: Record<string, unknown>,
) {
  for (const key in next)
    if (key !== 'children' && !Object.is(previous[key], next[key])) return false
  for (const key in previous)
    if (key !== 'children' && previous[key] !== undefined && !Object.hasOwn(next, key))
      return false
  return (
    Object.is(previous.children, next.children) ||
    (kind !== NodeKind.text && !isValue(previous.children) && !isValue(next.children))
  )
}

function applyProps(
  container: Container,
  txn: Commit,
  instance: PeachInstance,
  previous: Props | null,
  next: Props,
) {
  if (previous) invalidatePreparedTree(instance)
  container.pending.add(instance)
  if (previous) markDOMControl(instance)
  const node = instance.node
  const parent = instance.parent
  const portal = livePortalTarget(next.portalTarget)
  if (previous && parent && instance.placedPortalTarget !== portal) {
    instance.placedPortalTarget = portal
    if (parent.presents) container.presenters.add(parent)
    if (!instance.presentation)
      placeNativeChild(txn, parent, instance, parent.mounted.indexOf(instance))
  }
  const accessibility = next.accessibility,
    priorAccessibility = previous?.accessibility
  if (
    accessibility !== priorAccessibility &&
    (accessibility?.flags !== priorAccessibility?.flags ||
      accessibility?.role !== priorAccessibility?.role ||
      accessibility?.semanticRole !== priorAccessibility?.semanticRole ||
      accessibility?.htmlLabel !== priorAccessibility?.htmlLabel ||
      accessibility?.labelFor !== priorAccessibility?.labelFor ||
      accessibility?.container !== priorAccessibility?.container ||
      accessibility?.label !== priorAccessibility?.label ||
      accessibility?.hint !== priorAccessibility?.hint ||
      accessibility?.value !== priorAccessibility?.value ||
      accessibility?.identifier !== priorAccessibility?.identifier ||
      accessibility?.language !== priorAccessibility?.language ||
      accessibility?.largeContentTitle !== priorAccessibility?.largeContentTitle ||
      accessibility?.nativeID !== priorAccessibility?.nativeID ||
      accessibility?.pressed !== priorAccessibility?.pressed ||
      accessibility?.current !== priorAccessibility?.current ||
      accessibility?.hasPopup !== priorAccessibility?.hasPopup ||
      accessibility?.orientation !== priorAccessibility?.orientation ||
      accessibility?.required !== priorAccessibility?.required ||
      accessibility?.invalid !== priorAccessibility?.invalid ||
      accessibility?.disabled !== priorAccessibility?.disabled ||
      accessibility?.selected !== priorAccessibility?.selected ||
      accessibility?.readOnly !== priorAccessibility?.readOnly ||
      accessibility?.multiselectable !== priorAccessibility?.multiselectable ||
      accessibility?.busy !== priorAccessibility?.busy ||
      accessibility?.atomic !== priorAccessibility?.atomic ||
      accessibility?.liveOff !== priorAccessibility?.liveOff ||
      accessibility?.relevant !== priorAccessibility?.relevant ||
      accessibility?.level !== priorAccessibility?.level ||
      accessibility?.setSize !== priorAccessibility?.setSize ||
      accessibility?.positionInSet !== priorAccessibility?.positionInSet ||
      (['order', ...AccessibilityRelations] as const).some(
        (list) =>
          accessibility?.[list]?.length !== priorAccessibility?.[list]?.length ||
          accessibility?.[list]?.some(
            (id, index) => id !== priorAccessibility?.[list]?.[index],
          ),
      ) ||
      accessibility?.range?.[0] !== priorAccessibility?.range?.[0] ||
      accessibility?.range?.[1] !== priorAccessibility?.range?.[1] ||
      accessibility?.range?.[2] !== priorAccessibility?.range?.[2] ||
      accessibility?.actions?.length !== priorAccessibility?.actions?.length ||
      accessibility?.actions?.some(
        (action, index) =>
          action.name !== priorAccessibility?.actions?.[index]?.name ||
          action.label !== priorAccessibility?.actions?.[index]?.label,
      ))
  )
    setAccessibility(txn, instance, accessibility)
  if (
    (next.interactionId ?? '') !== (previous?.interactionId ?? '') ||
    !!next.interactionIgnore !== !!previous?.interactionIgnore
  )
    txn.setInteraction(node, next.interactionId ?? '', !!next.interactionIgnore)
  const usesRnStyle =
    !!container.nativeCSS &&
    (next.rnStyle !== undefined ||
      previous?.rnStyle !== undefined ||
      next.styleBindings !== undefined ||
      previous?.styleBindings !== undefined ||
      next.detachPointerEvents !== undefined ||
      previous?.detachPointerEvents !== undefined)
  if (
    usesRnStyle &&
    (previous === null ||
      previous.rnStyle !== next.rnStyle ||
      previous.styleBindings !== next.styleBindings ||
      previous.detachPointerEvents !== next.detachPointerEvents ||
      previous.hiddenDisplay !== next.hiddenDisplay)
  ) {
    syncRnStyle(container, txn, instance, next)
  }
  const released =
    previous?.style !== next.style ||
    previous?.rnStyle !== next.rnStyle ||
    previous?.styleBindings !== next.styleBindings ||
    previous?.children !== next.children
      ? detachChangedValueBindings(instance, next)
      : undefined
  const usesCssStyle =
    !!container.nativeCSS &&
    (next.cssStyle !== undefined || previous?.cssStyle !== undefined)
  if (!usesCssStyle && !usesRnStyle && (released || previous?.style !== next.style)) {
    const authored = staticStyle(next.style)
    if (previous?.style !== next.style) {
      txn.setStyle(node, styleRecord(authored), true)
      if (instance.disclosureHidden || instance.offscreen)
        txn.setStyle(node, styleRecord([display(instance, instance.offscreen, next)]))
    }
    restoreStyleBindings(
      instance,
      txn,
      released,
      instance.dom && container.nativeCSS ? undefined : authored,
    )
  } else restoreStyleBindings(instance, txn, released)
  if (container.nativeCSS && previous?.cssStyle !== next.cssStyle) {
    // the cascade compares these declarations with its stored style.
    txn.setCssElement(
      node,
      instance.kind === NodeKind.scroll ? '#scroll' : '#one-box',
      { inlineStyle: reactInlineStyle(next.cssStyle) },
      previous?.cssStyle && {},
    )
  }
  if (next.svgRoot && next.svgRoot !== previous?.svgRoot)
    container.dirtyVectors.add(instance)
  const line = next.polyline,
    beforeLine = previous?.polyline
  if (
    line !== beforeLine &&
    (!line ||
      !beforeLine ||
      line.width !== beforeLine.width ||
      line.cap !== beforeLine.cap ||
      line.join !== beforeLine.join ||
      line.miterLimit !== beforeLine.miterLimit ||
      line.trimStart !== beforeLine.trimStart ||
      line.trimEnd !== beforeLine.trimEnd ||
      line.color.some((value, index) => value !== beforeLine.color[index]) ||
      line.points.length !== beforeLine.points.length ||
      line.points.some(
        (point, index) =>
          point.x !== beforeLine.points[index]!.x ||
          point.y !== beforeLine.points[index]!.y,
      ))
  )
    txn.setPolyline(node, line ?? null)
  if (instance.kind === NodeKind.text) {
    const before = previous?.paragraph
    const paragraph = next.paragraph ?? (before ? DEFAULT_PARAGRAPH : undefined)
    if (
      paragraph &&
      (!next.paragraph ||
        !before ||
        Object.entries(paragraph).some(
          ([key, value]) => Reflect.get(before, key) !== value,
        ))
    )
      txn.setParagraph(node, paragraph)
    const text = textOf(next.children)
    if (!previous || text !== textOf(previous.children)) txn.setText(node, text)
  }
  if (next.source !== previous?.source) {
    let resource = 0
    if (next.source) {
      const existing = container.resources.get(next.source)
      resource = existing ?? txn.resourceCreate(next.source)
      if (existing === undefined) container.resources.set(next.source, resource)
    }
    txn.setImage(node, resource)
    instance.resource = resource
  }
  if (next.scroll && !sameScrollProps(next.scroll, previous?.scroll))
    txn.setScroll(node, next.scroll)
  if (next.list && next.list !== previous?.list) txn.setList(node, next.list)
  const reboundKey = previous != null && next.listKey !== previous.listKey
  if (
    next.listIndex !== undefined &&
    (next.listIndex !== previous?.listIndex || reboundKey)
  ) {
    if (reboundKey) txn.bindList(node, 0xffffffff)
    txn.bindList(node, next.listIndex)
  }
  const bits = observed(next, instance.parent, instance)
  if (bits !== (previous ? observed(previous, instance.parent, instance) : 0))
    txn.observe(node, bits)
  if (!!next.onChildFrame !== !!previous?.onChildFrame)
    for (const child of instance.mounted)
      if (child.node !== NODE_NONE)
        txn.observe(
          child.node,
          observed(child.props, null, child) | (next.onChildFrame ? Observe.frame : 0),
        )
  const desc = next.recognizer
  if (desc !== previous?.recognizer) {
    if (instance.recognizer && (!desc || desc.kind !== previous?.recognizer?.kind)) {
      instance.container.gesturing?.delete(instance.recognizer)
      txn.removeRecognizer(instance.recognizer)
      instance.recognizer = NODE_NONE
    }
    if (desc && instance.recognizer) txn.setRecognizer(instance.recognizer, desc)
    else if (desc) instance.recognizer = txn.addRecognizer(node, desc)
  }
  instance.props = next
  syncDomRoute(txn, instance)
  syncFocusRecord(txn, instance)
  syncHostState(txn, instance)
}

function markDescendantControls(instance: PeachInstance) {
  for (const child of instance.mounted) {
    if (isDOMInput(child.dom?.tag) || child.dom?.tag === 'select')
      instance.container.domControls.add(child)
    markDescendantControls(child)
  }
}

function isDOMInput(tag: string | undefined) {
  return tag === 'input' || tag === 'textarea'
}

function isDOMButton(dom: PeachInstance['dom']) {
  if (dom?.tag !== 'input') return dom?.tag === 'button'
  const type = inputType(dom.props.type)
  return type === 'button' || type === 'submit' || type === 'reset'
}

// the button elements the host has been told about
const hostButtons = new WeakSet<PeachInstance>()

function configureDOMButton(instance: PeachInstance) {
  const { core } = instance.container
  const button = !!core.configureButton && isDOMButton(instance.dom)
  if (button === hostButtons.has(instance)) return
  if (button) {
    hostButtons.add(instance)
    core.configureButton?.(instance.node)
  } else {
    hostButtons.delete(instance)
    core.clearDOMControl?.(instance.node)
  }
}

function markDOMControl(instance: Parent | null, includeAncestors = true) {
  if (!(instance instanceof PeachInstance) || (!includeAncestors && !instance.dom)) return
  const { core, domControls } = instance.container
  for (
    let node: Parent | null = instance.dom ? instance : instance.parent;
    node instanceof PeachInstance && node.dom;
    node = includeAncestors ? node.parent : null
  ) {
    if (node.dom.tag === 'details') domControls.add(node)
    if (node.presentation) domControls.add(node)
    if (
      (node.dom.tag === 'select' && core.configureSelect) ||
      (node.dom.tag === 'button' && core.configureButton) ||
      (isDOMInput(node.dom.tag) &&
        (core.domText ||
          core.configureInput ||
          isCheckable(inputType(node.dom.props.type)))) ||
      (node.dom.tag === 'progress' && core.configureProgress)
    ) {
      domControls.add(node)
    }
  }
}

// the other open details sharing this one's name
function detailsGroup(instance: PeachInstance) {
  const name = instance.dom?.props.name
  if (!name) return []
  return [...instance.container.nodes.values()].filter(
    (node) =>
      node !== instance &&
      node.details?.open &&
      !node.details.joining &&
      node.dom?.tag === 'details' &&
      node.dom.props.name === name,
  )
}

function setDetailsOpen(
  instance: PeachInstance,
  open: boolean,
  updateNative = true,
  exclusive = true,
) {
  const state = instance.details!
  if (state.open === open) return
  const before = state.open
  state.open = open
  if (updateNative) {
    state.revision++
    state.acknowledged = 0
  }
  queueDOMToggle(instance, state, before)
  if (open && exclusive)
    for (const other of detailsGroup(instance)) {
      setDetailsOpen(other, false)
      instance.container.domControls.add(other)
    }
}

// a pending toggle keeps its old state and moves behind the toggles queued since
function queueDOMToggle(instance: PeachInstance, state: DOMToggleState, before: boolean) {
  state.toggleFrom ??= before
  const task = {}
  state.toggleTask = task
  queueMicrotask(() => {
    if (state.toggleTask !== task) return
    if (instance.details !== state && instance.presentation !== state) return
    const from = state.toggleFrom
    state.toggleFrom = undefined
    dispatchDOMEvent(
      Object.assign(domEvent('toggle', instance, undefined, false, false), {
        oldState: from ? ('open' as const) : ('closed' as const),
        newState: state.open ? ('open' as const) : ('closed' as const),
      }),
    )
  })
}

function detailsSummary(instance: PeachInstance) {
  return instance.mounted.find((child) => child.dom?.tag === 'summary')
}

function prepareDetails(instance: PeachInstance) {
  const container = instance.container
  const authoredOpen = !!instance.dom?.props.open
  if (!instance.details) {
    let header: PeachInstance | undefined
    if (container.core.configureDisclosure) {
      header = new PeachInstance(
        NodeKind.box,
        { style: [style.ordinal('display', 'block'), style.point('height', 34)] },
        container,
      )
      const txn = transaction(container)
      materialize(container, txn, header)
      txn.insert(
        instance.node,
        header.node,
        instance.mounted.find((child) => !child.presentation)?.node ?? NODE_NONE,
        NODE_NONE,
      )
    }
    instance.details = {
      header,
      authoredOpen,
      open: false,
      acknowledged: 0,
      revision: 0,
      joining: true,
    }
    setDetailsOpen(instance, authoredOpen, true, false)
  }
  const state = instance.details
  if (state.authoredOpen !== authoredOpen) {
    state.authoredOpen = authoredOpen
    setDetailsOpen(instance, authoredOpen)
  }
  const summary = detailsSummary(instance)
  for (const child of instance.mounted) {
    const hidden = child === summary ? !!state.header : !state.open
    if (child.disclosureHidden === hidden) continue
    child.disclosureHidden = hidden
    if (child.rnStyleFacts !== undefined) {
      syncRnStyle(container, transaction(container), child, child.props)
    } else {
      transaction(container).setStyle(
        child.node,
        styleRecord([display(child, child.offscreen)]),
      )
    }
  }
}

function commitDetails(instance: PeachInstance) {
  const container = instance.container
  const state = instance.details!
  if (!state.header) return
  const summary = detailsSummary(instance)
  const spec = {
    label: summary ? domLabel(summary) : 'Details',
    accessibilityLabel: summary?.dom?.props['aria-label'],
    id: summary?.id ?? '',
    open: state.open,
    acknowledged: state.acknowledged,
    revision: state.revision,
  }
  const configured = JSON.stringify(spec)
  if (state.configured === configured) return
  state.configured = configured
  container.core.configureDisclosure?.(
    state.header.node,
    spec,
    (open, count, revision) => {
      if (
        instance.details !== state ||
        revision !== state.revision ||
        count <= state.acknowledged
      )
        return
      state.acknowledged = count
      runDiscreteSync(() => {
        const target = detailsSummary(instance)
        if (!target || !dispatchDOMClick(target).defaultPrevented)
          setDetailsOpen(instance, open, false)
        container.domControls.add(instance)
        flushCoreCommit(container)
      })
    },
  )
}

function dispatchDOMValue(instance: PeachInstance) {
  runDiscreteSync(() => {
    for (const type of ['input', 'change'] as const)
      dispatchDOMEvent(domEvent(type, instance, undefined, false))
  })
}

function dispatchPresentationEvent(
  instance: PeachInstance,
  type: DOMDialogEvent['type'],
) {
  const event = domEvent(type, instance, undefined, type === 'cancel', false)
  dispatchDOMEvent(event)
  return event
}

function beforePopoverToggle(instance: PeachInstance, open: boolean) {
  const event = Object.assign(
    domEvent('beforetoggle', instance, undefined, open, false),
    {
      oldState: open ? 'closed' : 'open',
      newState: open ? 'open' : 'closed',
    },
  )
  dispatchDOMEvent(event)
  return !event.defaultPrevented
}

function queueDialogClose(instance: PeachInstance) {
  queueMicrotask(() => {
    if (instance.presentation) dispatchPresentationEvent(instance, 'close')
  })
}

function setPresentationOpen(
  instance: PeachInstance,
  open: boolean,
  source?: PeachInstance,
) {
  const state = instance.presentation!
  if (state.open === open) return
  if (
    state.kind === 'popover' &&
    (!beforePopoverToggle(instance, open) || instance.presentation !== state)
  )
    return
  const { container } = instance
  state.open = open
  state.revision++
  state.acknowledged = 0
  if (state.kind === 'popover') {
    if (open) {
      state.source = source?.node
      const root = container.core.nodeBoundingClientRect(container.root.node)
      state.room = root.width - 20
      const trigger = source && container.core.nodeBoundingClientRect(source.node)
      state.triggerFrame = trigger
        ? { ...trigger, x: trigger.x - root.x, y: trigger.y - root.y }
        : { x: root.width / 2, y: root.height / 2, width: 1, height: 1 }
    }
    queueDOMToggle(instance, state, !open)
  }
  container.domControls.add(instance)
  if (state.kind === 'dialog') instance.toggleAttribute('open', open)
  flushCoreCommit(container)
}

function preparePresentation(instance: PeachInstance) {
  const state = instance.presentation!
  const authoredOpen = state.kind === 'dialog' && !!instance.dom?.props.open
  if (authoredOpen !== state.authoredOpen) {
    state.authoredOpen = authoredOpen
    state.open = authoredOpen
    state.modal = false
    state.revision++
    state.acknowledged = 0
  }
  if (state.mountedOpen === state.open) return
  const { container } = instance
  const txn = transaction(container)
  const registerBack = container.core.configurePresentation
    ? undefined
    : container.core.registerPresentationBack
  state.removeBack?.()
  state.removeBack =
    state.open && (state.kind === 'dialog' || state.outsidePress)
      ? registerBack?.(() => {
          if (state.kind === 'dialog') instance.requestClose()
          else instance.hidePopover()
        })
      : undefined
  if (state.mountedOpen === undefined || state.open) {
    const anchors = container.presentationAnchors
    anchors.delete(state.anchor)
    state.host =
      registerBack && state.open && state.kind === 'popover'
        ? [...anchors.values()].findLast(
            (layer) => layer.presentation?.open && layer.presentation.modal,
          )
        : undefined
    const previous = state.host
      ? ([...anchors.keys()].findLast(
          (anchor) => anchors.get(anchor)?.presentation?.host === state.host,
        ) ?? state.host.mounted.at(-1))
      : ([...anchors.keys()].findLast(
          (anchor) => !anchors.get(anchor)?.presentation?.host,
        ) ??
        container.root.mounted.findLast(
          (child) => !child.presentation && !child.placedPortalTarget,
        ))
    txn.insert(
      state.host?.node ?? container.root.node,
      state.anchor.node,
      NODE_NONE,
      previous?.node ?? NODE_NONE,
    )
    anchors.set(state.anchor, instance)
  }
  state.mountedOpen = state.open
  instance.syncCSS(txn)
  syncHostState(txn, instance)
  const pointerEvents = style.ordinal('pointerEvents', state.open ? 'box-none' : 'none')
  if (state.contentBox)
    txn.setStyle(
      state.contentBox.node,
      styleRecord([
        pointerEvents,
        // the anchor is only as wide as the trigger
        style.point('width', state.room ?? 0),
      ]),
    )
  const entries = [pointerEvents]
  if (registerBack || (state.kind === 'dialog' && state.open))
    entries.push(style.percent('width', 100), style.percent('height', 100))
  // the dialog's auto margins center it in the screen
  if (!registerBack && state.kind === 'dialog' && state.open)
    entries.push(
      style.ordinal('display', 'flex'),
      style.ordinal('flexDirection', 'column'),
      style.ordinal('alignItems', 'flex-start'),
    )
  if (registerBack) {
    entries.push(style.number('zIndex', 1_000_000))
    if (state.outsidePress) {
      txn.setStyle(
        state.outsidePress.node,
        styleRecord([style.ordinal('pointerEvents', state.open ? 'auto' : 'none')]),
      )
    }
  }
  const frame = state.triggerFrame
  if (state.open && frame)
    entries.push(
      style.point('left', frame.x),
      style.point('top', frame.y),
      style.point('width', frame.width),
      style.point('height', frame.height),
    )
  txn.setStyle(state.anchor.node, styleRecord(entries))
}

function setAccessibility(
  txn: Commit,
  instance: PeachInstance,
  accessibility: AccessibilityProps | undefined,
) {
  instance.accessibility = accessibility
  txn.setAccessibility(
    instance.node,
    accessibilityRecord(
      instance.topLayerHidden
        ? {
            ...accessibility,
            flags: (accessibility?.flags ?? 0) | AccessibilityFlag.hidden,
          }
        : accessibility,
    ),
  )
}

function syncTopLayerAccessibility(container: Container, txn: Commit) {
  const setHidden = (node: PeachInstance, hidden: boolean) => {
    if (node.topLayerHidden === hidden) return
    node.topLayerHidden = hidden
    if (node.dom) syncHostState(txn, node)
    else setAccessibility(txn, node, node.accessibility)
  }
  const layers = [...container.presentationAnchors]
  const modal = layers.findLastIndex(
    ([, instance]) => instance.presentation?.open && instance.presentation.modal,
  )
  for (const child of container.root.mounted) {
    if (!child.presentation) setHidden(child, modal !== -1)
  }
  layers.forEach(([anchor], index) => setHidden(anchor, index < modal))
}

const POPOVER_OPEN = 1 << pseudoStates.indexOf('popover-open')
const INDETERMINATE = 1 << pseudoStates.indexOf('indeterminate')
const indeterminate = new WeakSet<PeachInstance>()
const MODAL = 1 << pseudoStates.indexOf('modal')

function commitPresentation(instance: PeachInstance) {
  const { container } = instance
  const state = instance.presentation!
  const states = !state.open
    ? 0
    : state.kind === 'popover'
      ? POPOVER_OPEN
      : state.modal
        ? MODAL
        : 0
  if (container.nativeCSS && states !== (state.cssStates ?? 0)) {
    state.cssStates = states
    container.core.cssState?.(
      container.surface,
      instance.node,
      states,
      (POPOVER_OPEN | MODAL) & ~states,
    )
  }
  const frame = state.open ? container.core.nodeFrame(instance.node) : undefined
  const spec = {
    kind: state.kind,
    open: state.open,
    acknowledged: state.acknowledged,
    revision: state.revision,
    manual: state.kind === 'popover' && instance.dom?.props.popover === 'manual',
    source: state.source,
    contentSize: frame && { width: frame.width, height: frame.height },
    contentRect:
      state.open &&
      state.kind === 'popover' &&
      container.core.presentationContentSlot === false
        ? container.core.nodeBoundingClientRect(instance.node)
        : undefined,
  }
  const configured = JSON.stringify(spec)
  if (state.configured === configured) return
  state.configured = configured
  container.core.configurePresentation?.(
    state.anchor.node,
    { node: instance.node, slot: (state.contentBox ?? instance).node },
    spec,
    (count, revision) => {
      if (
        instance.presentation !== state ||
        revision !== state.revision ||
        count <= state.acknowledged
      )
        return
      state.acknowledged = count
      runDiscreteSync(() => {
        if (
          state.open &&
          (state.kind === 'popover' ||
            state.approvedDismissal === revision ||
            !dispatchPresentationEvent(instance, 'cancel').defaultPrevented)
        ) {
          if (state.kind === 'popover') beforePopoverToggle(instance, false)
          state.open = false
          container.domControls.add(instance)
          flushCoreCommit(container)
          if (state.kind === 'popover') queueDOMToggle(instance, state, true)
          else queueDialogClose(instance)
        } else commitPresentation(instance)
      })
    },
    (revision) => {
      if (instance.presentation !== state || !state.open || revision !== state.revision)
        return false
      return runDiscreteSync(() => {
        const approved = !dispatchPresentationEvent(instance, 'cancel').defaultPrevented
        state.approvedDismissal = approved ? revision : undefined
        return approved
      })
    },
  )
}

const LABELABLE = new Set([
  'button',
  'input',
  'meter',
  'output',
  'progress',
  'select',
  'textarea',
])

// the control `for` names, else the first labelable element inside the label
function labeledControl(label: PeachInstance): PeachInstance | undefined {
  const id = label.dom?.props.htmlFor
  if (id !== undefined) {
    for (const node of label.container.nodes.values())
      if (node.id === id)
        return node.dom && LABELABLE.has(node.dom.tag) ? node : undefined
    return undefined
  }
  const search = (node: PeachInstance): PeachInstance | undefined => {
    for (const child of node.mounted) {
      if (child.dom && LABELABLE.has(child.dom.tag)) return child
      const found = search(child)
      if (found) return found
    }
  }
  return search(label)
}

// a label passes its click to its control with the same pointer and position
function forwardedClick(control: PeachInstance, click: WebEvent) {
  const init =
    click instanceof WebPointerEvent
      ? {
          clientX: click.clientX,
          clientY: click.clientY,
          screenX: click.screenX,
          screenY: click.screenY,
          detail: click.detail,
          button: click.button,
          buttons: click.buttons,
          ctrlKey: click.ctrlKey,
          shiftKey: click.shiftKey,
          altKey: click.altKey,
          metaKey: click.metaKey,
          pointerId: click.pointerId,
          pointerType: click.pointerType,
          isPrimary: click.isPrimary,
        }
      : {}
  const event = clickEvent(control, click.timeStamp, init)
  event.isTrusted = click.isTrusted
  return event
}

function optionSelect(option: PeachInstance): PeachInstance | undefined {
  if (option.dom?.tag !== 'option') return undefined
  for (
    let at = parentInstance(option);
    at instanceof PeachInstance;
    at = parentInstance(at)
  )
    if (at.dom?.tag === 'select') return at
}

// the radios sharing this one's name and form
function radioGroup(radio: PeachInstance) {
  const name = radio.dom?.props.name
  if (!name) return [radio]
  const form = formOwner(radio)
  return [...radio.container.nodes.values()].filter(
    (node) =>
      node.dom?.tag === 'input' &&
      inputType(node.dom.props.type) === 'radio' &&
      node.dom.props.name === name &&
      formOwner(node) === form,
  )
}

// a checked radio unchecks the rest of its group; one not committed yet
// checks its own default against the group when it is
function uncheckRadioGroup(radio: PeachInstance, configure = configureDOMInput) {
  if (inputType(radio.dom?.props.type) !== 'radio') return
  for (const other of radioGroup(radio))
    if (other !== radio && domCheckedSeeded(other) && domInputChecked(other))
      writeDOMInput(other, false, () => configure(other))
}

function writeChecked(
  input: PeachInstance,
  checked: boolean,
  configure = configureDOMInput,
) {
  writeDOMInput(input, checked, () => configure(input))
  if (checked) uncheckRadioGroup(input, configure)
}

// the browser sends submit, so it is trusted even after requestSubmit()
function submitForm(form: PeachInstance, submitter: PeachInstance | null) {
  if (
    !form.hasAttribute('novalidate') &&
    !submitter?.hasAttribute('formnovalidate') &&
    !validateForm(form, true)
  )
    return
  const event = asDOMEvent(
    new WebSubmitEvent('submit', {
      bubbles: true,
      cancelable: true,
      composed: true,
      submitter,
    }),
    'submit',
    form,
  )
  event.isTrusted = true
  dispatchDOMEvent(event)
  if (!event.defaultPrevented) fillFormData(new FormData(), form, submitter)
}

function submitFromField(field: PeachInstance) {
  if (domDisabled(field)) return
  const form = formOwner(field)
  if (!form) return
  let submitter: PeachInstance | undefined
  let implicitBlockers = 0
  for (const control of form.container.nodes.values()) {
    const dom = control.dom
    if (
      !dom ||
      (dom.tag !== 'button' && dom.tag !== 'input') ||
      formOwner(control) !== form
    )
      continue
    if (dom.tag === 'input' && isTextInput(inputType(dom.props.type))) implicitBlockers++
    if (
      dom.tag === 'button' &&
      (dom.props.type ?? 'submit') === 'submit' &&
      (!submitter ||
        submitter.compareDocumentPosition(control) & DOCUMENT_POSITION.preceding)
    )
      submitter = control
  }
  runDiscreteSync(() => {
    if (submitter) {
      if (!domDisabled(submitter)) dispatchDOMClick(submitter)
    } else if (implicitBlockers === 1) submitForm(form, null)
  })
}

// the reset event, then each control of the form back to its default
function resetForm(form: PeachInstance) {
  const event = domEvent('reset', form)
  dispatchDOMEvent(event)
  if (event.defaultPrevented) return
  const { container } = form
  commitDOMInputs(container, configureDOMInput, (configure) => {
    for (const node of container.nodes.values()) {
      if (!(node instanceof TextFieldInstance) || formOwner(node) !== form) continue
      if (node instanceof InputInstance && isCheckable(inputType(node.dom?.props.type)))
        writeChecked(node, node.defaultChecked, configure)
      else writeDOMInput(node, node.defaultValue, () => configure(node))
    }
  })
}

function isFileInput(instance: PeachInstance) {
  return instance.dom?.tag === 'input' && inputType(instance.dom.props.type) === 'file'
}

// one picker at a time per input; its result fills the input's files and
// sends input and change, and a dismissed picker sends cancel
const picking = new WeakSet<PeachInstance>()
function openFilePicker(input: PeachInstance) {
  const props = input.dom?.props
  if (!props || picking.has(input)) return
  const request = pickFiles(acceptTokens(props.accept), !!props.multiple)
  if (!request) return
  picking.add(input)
  void request
    .then((files) => {
      if (!input.dom) return
      if (!files) {
        dispatchDOMEvent(domEvent('cancel', input, undefined, false))
        return
      }
      setChosenFiles(input, new FileList(props.multiple ? files : files.slice(0, 1)))
      dispatchDOMValue(input)
    })
    .finally(() => picking.delete(input))
}

// the activation of the nearest activatable element on a click's path
function activateDOMClick(path: readonly PeachInstance[], click: WebEvent) {
  const source = path.find(
    ({ dom }) =>
      dom?.tag === 'button' ||
      dom?.tag === 'label' ||
      dom?.tag === 'summary' ||
      dom?.tag === 'input' ||
      dom?.tag === 'select' ||
      dom?.tag === 'textarea' ||
      (dom?.tag === 'a' && dom.props.href),
  )
  const dom = source?.dom
  if (!source || !dom || domDisabled(source)) return
  const { tag, props } = dom
  if (tag === 'label') {
    const control = labeledControl(source)
    if (control && !path.includes(control) && !domDisabled(control)) {
      control.focus()
      dispatchClick(control, forwardedClick(control, click))
    }
    return
  }
  if (tag === 'summary') {
    const details = parentInstance(source)
    if (
      details instanceof PeachInstance &&
      details.details &&
      detailsSummary(details) === source
    )
      details.open = !details.open
    return
  }
  if (isFileInput(source)) {
    openFilePicker(source)
    return
  }
  if (
    tag !== 'button' &&
    tag !== 'a' &&
    !(tag === 'input' && ['submit', 'reset', 'image'].includes(inputType(props.type)))
  )
    return
  if (tag === 'a' && props.href) {
    source.container.core.openLink?.(props.href)
    return
  }
  const form = formOwner(source)
  // a button with no type submits its form
  if (form && ['submit', 'image'].includes(props.type ?? 'submit')) {
    submitForm(form, source)
    return
  }
  if (form && props.type === 'reset') {
    resetForm(form)
    return
  }
  if (!props.popoverTarget) return
  for (const target of source.container.nodes.values()) {
    const state = target.presentation
    if (state?.kind !== 'popover' || target.id !== props.popoverTarget) continue
    const action = props.popoverTargetAction
    setPresentationOpen(
      target,
      action === 'show' || (action !== 'hide' && !state.open),
      source,
    )
    return
  }
}

function domEvent<Type extends string>(
  type: Type,
  target: PeachInstance,
  timeStamp = performance.now(),
  cancelable = true,
  bubbles = true,
): DOMEvent<Type> {
  const event = asDOMEvent(
    new WebEvent(type, { bubbles, cancelable, composed: true }),
    type,
    target,
  )
  event.timeStamp = timeStamp
  event.isTrusted = true
  return event
}

function asDOMEvent<E extends WebEvent, Type extends string>(
  event: E,
  type: Type,
  target: PeachInstance,
) {
  const current: { currentTarget: PeachInstance | null } = { currentTarget: null }
  return Object.assign(event, { type, target }, current)
}

const isInstance = (value: unknown): value is PeachInstance =>
  value instanceof PeachInstance

// dispatches through the target's ancestors, capture then bubble, as React DOM
// does in the browser; `handler` replaces the React prop the event type names,
// and null runs listeners only
function dispatchDOMEvent<Event extends DOMEvent<string>>(
  event: Event,
  handler?:
    | ((props: DOMProps, capture: boolean) => ((event: Event) => void) | undefined)
    | null,
) {
  const react = handler === null ? null : (handler ?? reactHandler(event.type) ?? null)
  if (oneRenderer && isDiscreteInputEvent(event))
    return runWithInput(() => dispatchPath(event, event.target, isInstance, react))
  return dispatchPath(event, event.target, isInstance, react)
}

// load and error do not bubble; React runs onLoad and onError at the target only
function dispatchDOMImage(target: PeachInstance, event: PeachResourceEvent) {
  imageSettled(target, event, (type) =>
    dispatchDOMEvent(domEvent(type, target, performance.now(), false, false)),
  )
}

// scroll and scrollend do not bubble; React runs onScroll at the target only
function dispatchDOMScroll(
  target: PeachInstance,
  type: 'scroll' | 'scrollend',
  userInitiated: boolean,
) {
  const event = Object.assign(domEvent(type, target, performance.now(), false, false), {
    userInitiated,
  })
  // a native scroll host is no element, so only its own listeners hear it
  if (target.dom) dispatchDOMEvent(event)
  else dispatchOuter(event, target)
}

function dispatchDOMMotion(target: PeachInstance, motion: PeachCssMotionEvent) {
  const { kind, name, elapsed } = motion
  const type = MOTION_TYPES[kind]
  if (!type) return
  const init = { bubbles: true, cancelable: true, elapsedTime: elapsed }
  const event = asDOMEvent(
    type.startsWith('animation')
      ? new WebAnimationEvent(type, { ...init, animationName: name })
      : new WebTransitionEvent(type, { ...init, propertyName: name }),
    type,
    target,
  )
  event.timeStamp = motion.timeMs
  event.isTrusted = true
  dispatchDOMEvent(event)
}

function dispatchDOMClick(
  target: PeachInstance,
  native?: PeachGestureEvent | PeachAccessibilityActionEvent,
  tapCount = 1,
) {
  const point = native && 'surfaceX' in native ? native : undefined
  return dispatchClick(
    target,
    clickEvent(target, native?.timeMs, {
      ...(point?.modifiers && modifierKeys(point.modifiers)),
      clientX: point?.surfaceX ?? 0,
      clientY: point?.surfaceY ?? 0,
      screenX: point?.surfaceX ?? 0,
      screenY: point?.surfaceY ?? 0,
      // assistive activation, like a key, has no pointer
      detail: point ? tapCount : 0,
      pointerId: point ? 1 : -1,
      pointerType: point
        ? (target.container.core.pointerType?.(target.container.surface) ?? 'touch')
        : '',
      isPrimary: !!point,
    }),
  )
}

// click is a PointerEvent in Chromium
function clickEvent(
  target: PeachInstance,
  timeStamp: number | undefined,
  init: ConstructorParameters<typeof WebPointerEvent>[1],
): DOMClickEvent {
  const event = asDOMEvent(
    new WebPointerEvent('click', {
      ...init,
      bubbles: true,
      cancelable: true,
      composed: true,
    }),
    'click',
    target,
  )
  if (timeStamp !== undefined) event.timeStamp = timeStamp
  event.isTrusted = true
  return event
}

// a click with its activation: a checkbox flips and a radio checks before the
// click's listeners, and both restore if one cancels it; React sends onChange
// from the click when it changed, then the browser sends input and change, and
// a controlled `checked` wins again once the event is over
function dispatchClick<E extends WebEvent>(target: PeachInstance, event: E) {
  const input = target instanceof InputInstance && !domDisabled(target)
  const type = input ? inputType(target.dom?.props.type) : undefined
  const checkable = input && !!type && isCheckable(type)
  const wasChecked = checkable && target.checked
  const wasIndeterminate = checkable && target.indeterminate
  const group = type === 'radio' ? radioGroup(target) : []
  const previous = group.find(domInputChecked)
  if (checkable && type === 'checkbox') {
    target.indeterminate = false
    writeChecked(target, !wasChecked)
  } else if (type === 'radio') writeChecked(target, true)
  const inputs = type === 'radio' ? group : [target]
  let elements: readonly PeachInstance[] | undefined
  const path = () => (elements ??= elementPath(target, isInstance))
  dispatchRouted(
    event,
    target,
    true,
    checkable
      ? () => {
          if (target.checked !== wasChecked) {
            const changed = domEvent('change', target, event.timeStamp, false)
            Reflect.set(changed, 'nativeEvent', event)
            dispatchReactPhases(changed, path())
          }
          // React restores controlled inputs at the end of its own listener,
          // after the updates its handlers made
          flushSyncWork()
          for (const input of inputs) {
            commitDOMChecked(input)
            configureDOMInput(input)
          }
        }
      : undefined,
  )
  if (checkable && target.checked !== wasChecked) {
    if (event.defaultPrevented) {
      target.indeterminate = wasIndeterminate
      if (previous) writeChecked(previous, true)
      else writeChecked(target, wasChecked)
    } else {
      dispatchDOMEvent(domEvent('input', target, event.timeStamp, false))
      dispatchPath(
        domEvent('change', target, event.timeStamp, false),
        target,
        isInstance,
        null,
      )
    }
  }
  if (!event.defaultPrevented) activateDOMClick(path(), event)
  return event
}

// the root's hover recognizer begins then turns active on the first move,
// reports each move while active, and ends when the mouse leaves the surface
function dispatchDOMHover(container: Container, event: PeachGestureEvent) {
  if (event.state === GestureState.began || event.state === GestureState.possible) return
  const left = event.state !== GestureState.active
  domPointers(container).hover(
    left ? undefined : elementAt(container, event.hit),
    event.surfaceX,
    event.surfaceY,
    event.timeMs,
    event.modifiers,
  )
}

function dispatchDOMWheel(container: Container, event: PeachWheelEvent) {
  const target = container.nodes.get(event.node)
  let prevented = false
  if (target) {
    const wheel = new WebWheelEvent('wheel', {
      bubbles: true,
      composed: true,
      cancelable: event.held !== 0,
      clientX: event.surfaceX,
      clientY: event.surfaceY,
      screenX: event.surfaceX,
      screenY: event.surfaceY,
      deltaX: event.deltaX,
      deltaY: event.deltaY,
    })
    wheel.offsetX = event.offsetX
    wheel.offsetY = event.offsetY
    wheel.isTrusted = true
    wheel.timeStamp = event.timeMs
    dispatchRouted(wheel, target, true)
    prevented = wheel.defaultPrevented
  }
  if (event.held) container.core.wheelResolve(event.surface, event.held, prevented)
}

function dispatchDOMLongPress(instance: PeachInstance, event: PeachGestureEvent) {
  if (event.state !== GestureState.active) return
  domPointers(instance.container).contextMenu(
    instance,
    event.surfaceX,
    event.surfaceY,
    event.timeMs,
  )
}

function dispatchDOMTap(instance: PeachInstance, event: PeachGestureEvent) {
  if (event.state !== GestureState.ended) return
  const { core, nodes, surface } = instance.container
  const { surfaceX: x, surfaceY: y } = event
  const hit = core.hitTest?.(x, y, surface, instance.node)
  if (hit === undefined) {
    dispatchDOMClick(instance, event)
    return
  }
  if (!hit) return
  const hitNode =
    nodes.get(hit) ??
    instance.container.nativeTapTarget?.(instance, hit, event.surfaceX, event.surfaceY)
  let target: PeachInstance | undefined
  for (
    let node: Parent | undefined | null = hitNode;
    node instanceof PeachInstance;
    node = node.parent
  ) {
    if (node.dom && node.dom.tag !== '#text') target ??= node
    if (node.dom && node.dom.tag !== '#text' && domDisabled(node)) return
    if (node === instance && target) {
      const click = target
      domPointers(instance.container).tap(
        click,
        event.surfaceX,
        event.surfaceY,
        event.timeMs,
        (detail) => {
          dispatchDOMClick(click, event, detail)
          return click
        },
        event.modifiers,
      )
      return
    }
  }
}

// the element the core hit tests at a surface point
function hitElement(container: Container, x: number, y: number, root?: PeachNode) {
  return elementAt(
    container,
    container.core.hitTest?.(
      x,
      y,
      container.surface,
      root === container.root.node ? undefined : root,
    ),
  )
}

function elementAt(container: Container, hit: PeachNode | undefined) {
  for (
    let node: Parent | undefined | null =
      hit === undefined ? undefined : container.nodes.get(hit);
    node instanceof PeachInstance;
    node = node.parent
  )
    if (node.dom && node.dom.tag !== '#text') return node
}

function domPointers(container: Container) {
  return (container.pointers ??= new DOMPointers<PeachInstance>(
    {
      hit: (x, y, root) => hitElement(container, x, y, root),
      element: (node) => elementAt(container, node),
      popup(node) {
        if (!container.core.configurePresentation) return
        for (let at: Parent | null = node; at instanceof PeachInstance; at = at.parent)
          if (at.presentation?.kind === 'popover' || at.presentation?.modal)
            return at.node
      },
      rect: (node) =>
        node.isConnected ? container.core.nodeBoundingClientRect(node.node) : undefined,
      contains(ancestor, node) {
        for (let at: Parent | null = node; at; at = parentInstance(at))
          if (at === ancestor) return true
        return false
      },
      parent(node) {
        for (let at = node.parent; at instanceof PeachInstance; at = at.parent)
          if (at.dom && at.dom.tag !== '#text') return at
      },
      crossing: (from, to) => pointerCrossing(container, from, to),
      dispatch(event, target, react = true) {
        runWithDiscreteEventPriority(
          () => dispatchRouted(event, target, react),
          isDiscreteInputEvent(event),
        )
      },
      dispatchReact(event, target, nodes) {
        runWithDiscreteEventPriority(
          () => dispatchReact(event, target, nodes),
          isDiscreteInputEvent(event),
        )
      },
    },
    container.core.pointerType?.(container.surface),
  ))
}

const SCROLL_TYPES = new Set(['scroll', 'scrollend'])
const routeBits = (types: Iterable<string>) => {
  let bits = 0
  for (const type of types) bits |= 1 << DOM_ROUTE_INDEX.get(type)!
  return bits
}
const POINTER_BITS = routeBits(POINTER_TYPES)
const MOUSE_BITS = routeBits(MOUSE_TYPES)

const WHEEL_BIT = routeBits(['wheel'])
const NO_LISTEN: DomListen = { reactCapture: 0, reactBubble: 0, capture: 0, bubble: 0 }

// the routed types an element's React props and listeners handle
function domListenOf(instance: PeachInstance): DomListen {
  const react = instance.reactListen
  const own = listenerMasks(instance, DOM_ROUTE_INDEX)
  const next = {
    reactCapture: react.capture,
    reactBubble: react.bubble,
    capture: own.capture,
    bubble: own.bubble,
  }
  return sameDomListen(next, instance.domListen) ? instance.domListen : next
}

// presented and portaled content propagates to its React parent, which is not
// its parent in the scene
const routeParent = (instance: PeachInstance) =>
  (instance.presentation || instance.placedPortalTarget) &&
  instance.parent instanceof PeachInstance
    ? instance.parent.node
    : NODE_NONE

// tells the core which DOM handlers the node holds and where its events go next;
// a core with the cascade also takes its taps from them (dom/element_state.h)
function syncDomRoute(txn: Commit, instance: PeachInstance) {
  if (!instance.container.core.domRoute && !instance.container.nativeCSS) return
  // the core takes the React handlers from the element record
  const { capture, bubble } = instance.domListen
  const own = instance.domRouteSent?.listen
  const listen =
    !capture && !bubble
      ? NO_LISTEN
      : own && own.capture === capture && own.bubble === bubble
        ? own
        : { reactCapture: 0, reactBubble: 0, capture, bubble }
  const parent = routeParent(instance)
  const dom = instance.dom
  const flags =
    !instance.container.nativeCSS && dom && dom.tag !== '#text'
      ? DomListenFlag.element | (dom.props.disabled ? DomListenFlag.disabled : 0)
      : 0
  const { owner, after } = documentPlace(instance)
  const sent = instance.domRouteSent
  if (
    sent
      ? sent.parent === parent &&
        sent.flags === flags &&
        sent.owner === owner &&
        sent.after === after &&
        sameDomListen(sent.listen, listen)
      : parent === NODE_NONE && owner === NODE_NONE && !flags && listen === NO_LISTEN
  )
    return
  const route = { listen, parent, flags, owner, after }
  instance.domRouteSent = route
  if (parent < 0 || owner < 0 || after < 0) instance.container.unnamedRoutes.push(route)
  txn.setDomListen(instance.node, parent, flags, listen, owner, after)
}

const UNPLACED = { owner: NODE_NONE, after: NODE_NONE }

// a dialog or popover is drawn from the root, and takes its styles from where the document has
// it. portaled content comes last in its target, which it names as its own sibling
function documentPlace(instance: PeachInstance) {
  const parent = instance.presentation && (instance.placedPortalTarget ?? instance.parent)
  if (!parent) return UNPLACED
  if (instance.placedPortalTarget) return { owner: parent.node, after: parent.node }
  parent.presents = true
  const at = parent.mounted.indexOf(instance)
  const before = parent.mounted.findLast(
    (child, index) => index < at && !child.placedPortalTarget && child.node !== NODE_NONE,
  )
  return { owner: parent.node, after: before?.node ?? NODE_NONE }
}

function placePresentations(container: Container) {
  for (const parent of container.presenters) {
    parent.presents = false
    for (const child of parent.mounted)
      if (child.presentation && container.nodes.get(child.node) === child)
        syncDomRoute(transaction(container), child)
  }
  container.presenters.clear()
}

const routeBuffers: { bytes: Uint8Array; view: DataView }[] = []
let routeDepth = 0

function routeBuffer(capacity: number) {
  const bytes = new Uint8Array(DOM_ROUTE_STEP_BYTES * capacity)
  return { bytes, view: new DataView(bytes.buffer) }
}

let boundaryBuffer = routeBuffer(64)
function pointerCrossing(
  { core, nodes }: Container,
  from: PeachInstance | undefined,
  to: PeachInstance | undefined,
) {
  const left: PeachInstance[] = []
  const entered: PeachInstance[] = []
  if (!core.domRoute) {
    const fromPath = from ? elementPath(from, isInstance) : left
    const toPath = to ? elementPath(to, isInstance) : entered
    while (fromPath.length && toPath.length && fromPath.at(-1) === toPath.at(-1)) {
      fromPath.pop()
      toPath.pop()
    }
    return { left: fromPath, entered: toPath.reverse(), hears: () => true }
  }
  const unheard = new Map<PeachInstance, number>()
  const target = from?.node ?? NODE_NONE
  const related = to?.node ?? NODE_NONE
  let count = core.domRoute(
    target,
    0,
    DomRouteFlag.boundary,
    boundaryBuffer.bytes,
    related,
  )
  if (count * DOM_ROUTE_STEP_BYTES > boundaryBuffer.bytes.byteLength) {
    boundaryBuffer = routeBuffer(count)
    count = core.domRoute(target, 0, DomRouteFlag.boundary, boundaryBuffer.bytes, related)
  }
  for (let index = 0; index < count; index++) {
    const offset = index * DOM_ROUTE_STEP_BYTES
    const node = nodes.get(readHandle(boundaryBuffer.view, offset))
    if (!node) continue
    if (boundaryBuffer.view.getUint32(offset + 8, true) === DomStep.leave) left.push(node)
    else entered.push(node)
    unheard.set(node, boundaryBuffer.view.getUint32(offset + 12, true))
  }
  return {
    left,
    entered,
    hears: (node: PeachInstance, type: string) =>
      ((unheard.get(node)! >>> DOM_ROUTE_INDEX.get(type)!) & 1) === 0,
  }
}

// runs a routed type at target through the handlers the core says it reaches
function dispatchRouted<E extends WebEvent>(
  event: E,
  target: PeachInstance,
  react: boolean,
  reactAfter?: () => void,
) {
  const { core, nodes } = target.container
  const type = DOM_ROUTE_INDEX.get(event.type)
  const handler = react ? (reactHandler<E, DOMProps>(event.type) ?? null) : null
  if (type === undefined || !core.domRoute)
    return dispatchPath(event, target, isInstance, handler, reactAfter)
  const flags =
    (event.bubbles ? DomRouteFlag.bubbles : 0) | (react ? DomRouteFlag.react : 0)
  // a handler can synchronously dispatch another event
  const depth = routeDepth++
  try {
    let buffer = routeBuffers[depth] ?? (routeBuffers[depth] = routeBuffer(64))
    let count = core.domRoute(target.node, type, flags, buffer.bytes)
    if (count * DOM_ROUTE_STEP_BYTES > buffer.bytes.byteLength) {
      buffer = routeBuffers[depth] = routeBuffer(count)
      count = core.domRoute(target.node, type, flags, buffer.bytes)
    }
    return dispatchRoute(
      event,
      target,
      count,
      (index) => nodes.get(readHandle(buffer.view, index * DOM_ROUTE_STEP_BYTES)),
      (index) => buffer.view.getUint32(index * DOM_ROUTE_STEP_BYTES + 8, true),
      () => [...elementPath(target, isInstance), ...outerTargetList()],
      handler,
      reactAfter,
    )
  } finally {
    routeDepth--
  }
}

// a listener added through the ref changes what the core sends this element
function refreshDOMListeners(instance: PeachInstance, type: string) {
  const dom = instance.dom
  if (!instance.node) return
  if (!dom) {
    // a native scroll host reports its scroll only while something hears it
    if (SCROLL_TYPES.has(type)) instance.refreshObserved()
    return
  }
  commitHostMutation(instance, (txn) => {
    instance.syncCSS(txn)
    applyProps(
      instance.container,
      txn,
      instance,
      instance.props,
      nativeDOMProps(instance, dom),
    )
  })
}

function refreshStylesheets(container: Container) {
  const native = container.nativeCSS
  if (!native) return
  // styles created during render join the same core commit as their elements.
  const previousSheets = native.registeredSheets
  if (previousSheets || container.stylesheetDirty) flushNativeStylesheetUpdates()
  const registeredSheets = getNativeStylesheets()
  const registryChanged =
    previousSheets !== undefined && previousSheets !== registeredSheets
  if (!container.stylesheetDirty && !registryChanged && !native.dirtySheets?.size) return
  const orderChanged =
    container.stylesheetDirty ||
    (registryChanged &&
      (previousSheets.length !== registeredSheets.length ||
        registeredSheets.some(
          (sheet, index) => sheet.key !== previousSheets[index]?.key,
        )))
  container.stylesheetDirty = false
  const sync = (
    identity: PeachInstance | string,
    index: number,
    source: NativeStylesheet['source'],
    completeRules?: boolean,
  ) => {
    const previous = native.sheets.get(identity)
    if (previous?.source === source) {
      if (previous.index !== index) {
        transaction(container).setCssSheet(1, previous.id, index)
        previous.index = index
      }
      previous.completeRules = completeRules
      return
    }
    const id = previous?.id ?? ++native.nextSheet
    // complete atomic rules can extend a sheet without invalidating its existing selectors.
    const append =
      previous?.completeRules &&
      completeRules &&
      typeof previous.source === 'string' &&
      typeof source === 'string' &&
      source.startsWith(previous.source)
    const content = append ? source.slice(previous.source.length) : source
    const bytes =
      typeof content === 'string'
        ? content
          ? getNativeCssCompiler().compileStylesheetRecords(
              content,
              container.core.styleSchema(),
            )
          : new Uint8Array(
              new Uint32Array([PCSS_MAGIC, PCSS_VERSION, container.core.styleSchema(), 0])
                .buffer,
            )
        : content
    // compiled files repeat classes, and a repeat needs no restyle.
    const compiled = completeRules && typeof source !== 'string'
    transaction(container).setCssSheet(
      append ? 6 : previous ? 2 : compiled ? 7 : 1,
      id,
      index,
      bytes,
    )
    native.sheets.set(identity, { id, index, source, completeRules })
  }
  if (orderChanged) {
    const sheets: [PeachInstance | string, NativeStylesheet['source'], boolean?][] = []
    let registryPlaced = false
    const visit = (parent: Parent) => {
      for (const child of parent.mounted) {
        if (child.dom?.tag !== 'style') {
          visit(child)
        } else if (child.dom.props.peachStylesheet) {
          if (registryPlaced) continue
          registryPlaced = true
          for (const sheet of registeredSheets)
            sheets.push([sheet.key, sheet.source, sheet.completeRules])
        } else {
          sheets.push([child, textOf(child.dom.props.children)])
        }
      }
    }
    visit(container.root)
    native.registeredSheets = registryPlaced ? registeredSheets : undefined
    const live = new Set(sheets.map(([identity]) => identity))
    for (const [old, sheet] of native.sheets)
      if (!live.has(old)) {
        transaction(container).setCssSheet(3, sheet.id, 0)
        native.sheets.delete(old)
      }
    sheets.forEach(([identity, source, completeRules], index) =>
      sync(identity, index, source, completeRules),
    )
  } else {
    if (registryChanged) {
      native.registeredSheets = registeredSheets
      for (const [index, sheet] of registeredSheets.entries()) {
        if (sheet === previousSheets[index]) continue
        const applied = native.sheets.get(sheet.key)
        if (applied) sync(sheet.key, applied.index, sheet.source, sheet.completeRules)
      }
    }
    if (native.dirtySheets) {
      for (const instance of native.dirtySheets) {
        const sheet = native.sheets.get(instance)
        if (sheet) sync(instance, sheet.index, textOf(instance.dom?.props.children))
      }
    }
  }
  native.dirtySheets?.clear()
}

function configureSvg(
  instance: PeachInstance,
  dom: DOMInstance,
  input: NonNullable<DOMInstance['svg']>['input'],
) {
  if (dom.svg) {
    dom.svg.input = input
    instance.container.dirtyVectors.add(instance)
  } else {
    const raster = instance.container.core.extension('stage-v1')
      ? svgRasterImages(() => {
          if (instance.node === NODE_NONE) return
          instance.container.dirtyVectors.add(instance)
          flushCoreCommit(instance.container)
        })
      : undefined
    const svg: NonNullable<DOMInstance['svg']> = {
      input,
      root: (nodes) => {
        const bytes = domSvgContent({
          ...svg.input,
          ...dom.svgSize,
          nodes,
          raster: raster?.read,
        })
        raster?.prune()
        return bytes
      },
    }
    dom.svg = svg
  }
}

function svgRasterImages(invalidate: () => void) {
  const images = new Map<string, { bytes?: Uint8Array; seen: boolean }>()
  return {
    read(source: string) {
      const previous = images.get(source)
      if (previous) {
        previous.seen = true
        return previous.bytes
      }
      const bytes = Uint8Array.from(atob(source), (byte) => byte.charCodeAt(0))
      const jpeg = bytes[0] === 0xff && bytes[1] === 0xd8
      const gif = String.fromCharCode(...bytes.subarray(0, 6)).startsWith('GIF8')
      const webp =
        String.fromCharCode(...bytes.subarray(0, 4)) === 'RIFF' &&
        String.fromCharCode(...bytes.subarray(8, 12)) === 'WEBP'
      if (!jpeg && !gif && !webp) return bytes
      const image: { bytes?: Uint8Array; seen: boolean } = { seen: true }
      images.set(source, image)
      void svgRasterPng(bytes).then((png) => {
        if (!png || images.get(source) !== image) return
        image.bytes = png
        invalidate()
      })
      return undefined
    },
    prune() {
      for (const [source, image] of images) {
        if (image.seen) image.seen = false
        else images.delete(source)
      }
    },
  }
}

async function svgRasterPng(bytes: Uint8Array<ArrayBuffer>) {
  try {
    const bitmap = await createImageBitmap(new Blob([bytes]))
    const canvas = new OffscreenCanvas(bitmap.width, bitmap.height)
    const context = canvas.getContext('2d')
    context?.drawImage(bitmap, 0, 0)
    bitmap.close()
    if (!context) return
    const png = await canvas.convertToBlob()
    return new Uint8Array(await png.arrayBuffer())
  } catch {
    // an invalid embedded image has no pixels
    return undefined
  }
}

function svgFrame(instance: PeachInstance, dom: DOMInstance) {
  if (dom.tag !== 'svg' || domSvgViewBox(dom.props.viewBox)) return
  const { container } = instance
  return (event: PeachFrameEvent) => {
    const size = container.core.nodeContentSize?.(instance.node) ?? event.frame
    if (dom.svgSize?.width === size.width && dom.svgSize.height === size.height) return
    dom.svgSize = size
    container.dirtyVectors.add(instance)
    flushCoreCommit(container)
  }
}

function domFrame(instance: PeachInstance, dom: DOMInstance) {
  const svg = svgFrame(instance, dom)
  if (!instance.presentation) return svg
  return (event: PeachFrameEvent) => {
    svg?.(event)
    if (instance.presentation?.open) {
      instance.container.domControls.add(instance)
      flushCoreCommit(instance.container)
    }
  }
}

if (!('ResizeObserver' in globalThis))
  Object.defineProperty(globalThis, 'ResizeObserver', {
    value: ResizeObserver,
    configurable: true,
    writable: true,
  })

// whether an update leaves everything nativeDOMProps reads as it was, so the
// element record carries the whole update
function keepsNativeProps(
  instance: PeachInstance,
  prior: DOMProps,
  next: DOMProps,
  listen: ReactListen,
) {
  const { tag, svg } = instance.dom!
  const react = instance.reactListen
  return (
    !!instance.container.nativeCSS &&
    !svg &&
    !instance.presentation &&
    !instance.video &&
    !isReplacedNode(tag) &&
    !isDOMInput(tag) &&
    tag !== 'iframe' &&
    tag !== 'svg' &&
    tag !== 'br' &&
    tag !== 'select' &&
    tag !== 'progress' &&
    react.capture === listen.capture &&
    react.bubble === listen.bubble &&
    react.other === listen.other &&
    prior.motion === next.motion &&
    sameCanvasStyle(prior.canvasStyle, next.canvasStyle)
  )
}

function sameCanvasStyle(a?: CanvasStyleProps, b?: CanvasStyleProps): boolean {
  if (a === b) return true
  if (!a || !b) return false
  return (
    a.role === b.role &&
    a.minZoom === b.minZoom &&
    a.captionLift === b.captionLift &&
    a.rimShadowZoom === b.rimShadowZoom &&
    a.outlineWidth === b.outlineWidth &&
    a.outlineRadius === b.outlineRadius &&
    a.outlineMaxRadius === b.outlineMaxRadius &&
    a.labelWidth === b.labelWidth &&
    a.labelClearance === b.labelClearance
  )
}

function nativeDOMProps(instance: PeachInstance, dom: DOMInstance): Props {
  const { tag, props } = dom
  if (tag === '#text') return instance.props
  const { container } = instance
  const { core } = container
  const listen = (instance.domListen = domListenOf(instance))
  const heard = listen.reactCapture | listen.reactBubble | listen.capture | listen.bubble
  const mousing = !!(heard & MOUSE_BITS)
  const hiddenProxy = tag === 'input' && isHiddenFormProxyInput(props)
  const nativeInput =
    isDOMInput(tag) &&
    !hiddenProxy &&
    hasNativeDOMInput(core, inputType(tag === 'textarea' ? 'text' : props.type))
  if (tag === 'video' && core.videoState && core.videoCommand) {
    instance.video ??= new DOMVideo(
      () => instance.node,
      core.videoState,
      core.videoCommand,
      (event) =>
        dispatchDOMEvent(domEvent(event, instance, performance.now(), false, false)),
    )
  }
  // the core takes the element's taps and long presses (dom/element_state.h)
  const pointing =
    !!(heard & POINTER_BITS) ||
    (core.pointerType?.(container.surface) === 'mouse' && mousing)
  // one hover recognizer on the root follows the mouse once anything listens
  if ((pointing || mousing) && container.hover === undefined)
    container.hover = transaction(container).addRecognizer(container.root.node, HOVER)
  const nativeControl = !!(
    (tag === 'select' && core.configureSelect) ||
    nativeInput ||
    (tag === 'progress' && core.configureProgress)
  )
  instance.nativeControl =
    nativeControl || (tag === 'textarea' && !!core.configureTextarea)
  if (
    tag === 'svg' &&
    !sameSvgSource(props, dom.svg?.input.attributes, svgRootSourceKeys)
  ) {
    const attributes = {
      viewBox: props.viewBox,
      preserveAspectRatio: props.preserveAspectRatio,
      width: props.width,
      height: props.height,
    }
    const width = domSvgDimension(props.width)
    const height = domSvgDimension(props.height)
    configureSvg(instance, dom, {
      attributes,
      width: typeof width === 'number' ? width : 300,
      height: typeof height === 'number' ? height : 150,
    })
  }
  let motionStyle: ReturnType<typeof motionBindings>
  let styleChanged = false
  if (props.motion === dom.motionSource) {
    motionStyle = dom.motionStyle
  } else {
    dom.motionSource = props.motion
    motionStyle = dom.motionStyle = motionBindings(props.motion)
    styleChanged = true
  }
  let canvasEntries = dom.canvasStyleEntries
  if (!sameCanvasStyle(props.canvasStyle, dom.canvasStyleSource)) {
    dom.canvasStyleSource = props.canvasStyle
    canvasEntries = dom.canvasStyleEntries = props.canvasStyle
      ? canvasStyleEntries(props.canvasStyle)
      : undefined
    styleChanged = true
  }
  let combinedStyle = dom.combinedStyle
  if (styleChanged || combinedStyle === undefined) {
    combinedStyle = dom.combinedStyle =
      motionStyle && canvasEntries?.length
        ? [...motionStyle, ...canvasEntries]
        : canvasEntries?.length
          ? canvasEntries
          : motionStyle
  }
  return {
    style:
      tag === 'br'
        ? [LINE_BREAK]
        : instance.presentation?.kind === 'dialog' && core.configurePresentation
          ? DIALOG_CONTENT
          : combinedStyle,
    children: tag === 'br' ? '\n' : undefined,
    // an attribute holds a string, so a bundler's numeric asset id loads as one
    // and fails like any bad url instead of breaking the commit
    source: imageSource(
      tag === 'img' ? props.src : tag === 'video' ? props.poster : undefined,
    ),
    nativeContainer:
      tag === 'iframe' && core.iframeContainer
        ? core.iframeContainer(attributes(instance, dom), () =>
            dispatchDOMEvent(domEvent('load', instance, performance.now(), false, false)),
          )
        : instance.video?.configure(props),
    observe:
      (instance.presentation ? Observe.frame : 0) |
      (pointing ? Observe.touchSlop : 0) |
      // a wheel listener that is not passive holds the scroll for its answer
      (hasBlockingListener(instance, 'wheel')
        ? Observe.wheel | Observe.wheelBlocking
        : heard & WHEEL_BIT
          ? Observe.wheel
          : 0),
    svgRoot: dom.svg?.root,
    onFrame: domFrame(instance, dom),
    onTouch: pointing
      ? (event) => domPointers(instance.container).touch(event)
      : undefined,
    ...(tag === 'img' && {
      onLoad: (event: PeachResourceEvent) => dispatchDOMImage(instance, event),
      onError: (event: PeachResourceEvent) => dispatchDOMImage(instance, event),
    }),
    onScroll:
      instance.reactListen.other & ReactListenOther.scroll ||
      listensFor(instance, SCROLL_TYPES)
        ? (event) =>
            domScrollPhase(instance, event, (type, userInitiated) =>
              dispatchDOMScroll(instance, type, userInitiated),
            )
        : undefined,
  }
}

function imageSource(value: unknown) {
  if (value === undefined || value === null || value === '') return undefined
  return resolveImageURL(String(value))
}

const svgRootSourceKeys = ['viewBox', 'preserveAspectRatio', 'width', 'height']
const svgSourceKeys = [
  'viewBox',
  'preserveAspectRatio',
  'transform',
  'gradientTransform',
  'd',
  'points',
  'href',
  'xlinkHref',
]

function sameSvgSource(
  next: Record<string, unknown>,
  prior: Record<string, unknown> | undefined,
  keys: readonly string[],
) {
  return prior !== undefined && keys.every((key) => Object.is(next[key], prior[key]))
}

const specialBoxTags = new Set([
  '#text',
  'br',
  'canvas',
  'details',
  'dialog',
  'iframe',
  'img',
  'input',
  'progress',
  'select',
  'style',
  'svg',
  'textarea',
  'video',
])

// React event props that nativeDOMProps or syncHostState act on; pure tap/focus/form
// handlers live solely in the CSS element record's listen words.
const nativeHandlerProps = new Set<string>()
{
  const nativeEventTypes = new Set<string>([
    ...POINTER_TYPES,
    ...MOUSE_TYPES,
    'wheel',
    'scroll',
    'scrollend',
    'keydown',
    'keyup',
  ])
  for (const [prop, type] of REACT_PROP_TYPES) {
    if (nativeEventTypes.has(type)) nativeHandlerProps.add(prop)
  }
}

const EMPTY_PROPS: Props = {}
const EMPTY_DOM_PROPS: DOMProps = {}
const EMPTY_SVG_CHILDREN: SvgNode[] = []

function hasNoKeys(obj: object) {
  if (obj === EMPTY_PROPS || obj === EMPTY_DOM_PROPS) return true
  for (const _ in obj) return false
  return true
}

function hasOnlyChildrenString(props: Props) {
  if (typeof props.children !== 'string') return false
  for (const key in props) if (key !== 'children') return false
  return true
}

function sameDOMProps(prior: DOMProps, next: DOMProps): boolean {
  if (prior === next) return true
  const a: unknown = prior
  const b: unknown = next
  if (!isObjectRecord(a) || !isObjectRecord(b)) return false
  let count = 0
  for (const key in a) {
    ++count
    const av = a[key]
    const bv = b[key]
    if (key === 'children') {
      if (av === bv) continue
      if (
        typeof av === 'string' ||
        typeof av === 'number' ||
        typeof av === 'bigint' ||
        typeof bv === 'string' ||
        typeof bv === 'number' ||
        typeof bv === 'bigint'
      )
        return false
      continue
    }
    if (Object.is(av, bv)) continue
    if (
      key === 'style' &&
      isObjectRecord(av) &&
      isObjectRecord(bv) &&
      !Array.isArray(av) &&
      !Array.isArray(bv)
    ) {
      let sc = 0
      for (const field in av) {
        ++sc
        if (!Object.is(av[field], bv[field])) return false
      }
      for (const _ in bv) --sc
      if (sc !== 0) return false
      continue
    }
    return false
  }
  for (const _ in b) --count
  return count === 0
}

function isObjectRecord(value: unknown): value is Readonly<Record<string, unknown>> {
  return typeof value === 'object' && value !== null
}

// 0: needs nativeDOMProps/applyProps, 1: only className/style/children/ref, 2: plain with HTML attributes or tap/focus handlers
function classifyPlainProps(props: DOMProps): 0 | 1 | 2 {
  const record: unknown = props
  if (!isObjectRecord(record)) return 0
  let simple = true
  for (const key in record) {
    if (key === 'className' || key === 'style' || key === 'children' || key === 'ref')
      continue
    if (key === 'motion' || key === 'canvasStyle' || key === 'popover') return 0
    if (typeof record[key] === 'function' && nativeHandlerProps.has(key)) return 0
    simple = false
  }
  return simple ? 1 : 2
}

function materialize(
  container: Container,
  txn: Commit,
  instance: PeachInstance,
  includeControlAncestors = true,
  detached?: 'root' | 'child',
  parentNode: PeachNode = NODE_NONE,
  previousNode: PeachNode = NODE_NONE,
) {
  const dom = instance.dom
  const native = container.nativeCSS
  if (dom && native && !native.body) {
    const body = container.blockRoot ? ROOT_CSS.document : ROOT_CSS.native
    txn.setCssElement(container.root.node, 'body', body, undefined, true)
    if (container.rootKeys)
      txn.appendCss(container.root.node, txn.payload.state(FocusFlag.keys))
    native.body = body
  }
  const template = dom && native && staticTemplates.get(dom.props)
  if (template) {
    const nodes: PeachInstance[] = []
    const visit = (node: PeachInstance) => {
      nodes.push(node)
      for (const child of node.mounted) visit(child)
    }
    visit(instance)
    if (
      nodes.length === template.count &&
      template.textSlots.every((slot) => {
        const node = nodes[slot]!
        return node.parent instanceof PeachInstance && node.parent.directText === node
      })
    ) {
      const first = txn.instantiateTemplate(staticTemplateBytes(template), template.count)
      for (let index = 0; index < nodes.length; index++) {
        const node = nodes[index]!
        node.node = first - index
        container.nodes.set(node.node, node)
        container.pending.add(node)
        if (node.dom) {
          const { tag, props } = node.dom
          node.seedTemplateCSS(props)
        }
        const bits = observed(node.props, node.parent, node)
        if (bits) txn.observe(node.node, bits)
        if (node.offscreen) {
          txn.setStyle(node.node, styleRecord([display(node, true)]))
          if (retainActivityBackings) txn.setActivityVisibility(node.node, true)
        }
      }
      for (const slot of template.textSlots)
        txn.setText(first - slot, textOf(nodes[slot]!.props.children))
      markDOMControl(instance, includeControlAncestors)
      return
    }
  }
  if (dom?.tag === 'style') container.stylesheetDirty = true
  const kind =
    dom?.tag === 'dialog'
      ? 'dialog'
      : dom?.props.popover === '' ||
          dom?.props.popover === 'auto' ||
          dom?.props.popover === 'manual'
        ? 'popover'
        : undefined
  if (kind) {
    const anchor = new PeachInstance(
      NodeKind.box,
      { style: PRESENTATION_ANCHOR },
      container,
    )
    materialize(container, txn, anchor)
    // keep the native slot's layout separate from the popup's css and input scope.
    const contentBox =
      kind === 'popover'
        ? new PeachInstance(NodeKind.box, { style: POPOVER_CONTENT }, container)
        : undefined
    if (contentBox) materialize(container, txn, contentBox)
    const outsidePress =
      kind === 'popover' &&
      !container.core.configurePresentation &&
      dom?.props.popover !== 'manual' &&
      container.core.registerPresentationBack
        ? new PeachInstance(
            NodeKind.box,
            {
              style: TOP_LAYER_DISMISS,
              recognizer: TAP,
              onGesture: (event) => {
                if (event.state === GestureState.ended) instance.hidePopover()
              },
            },
            container,
          )
        : undefined
    if (outsidePress) materialize(container, txn, outsidePress)
    const open = kind === 'dialog' && !!dom?.props.open
    instance.presentation = {
      kind,
      anchor,
      contentBox,
      outsidePress,
      authoredOpen: open,
      open,
      acknowledged: 0,
      revision: 0,
    }
  }
  const plain =
    dom &&
    native &&
    !instance.presentation &&
    !instance.preparedTree &&
    !instance.hasEventListener &&
    !resizeObserve(instance) &&
    elementFacts(instance, dom.props) === dom.props &&
    Object.getPrototypeOf(dom.props) === Object.prototype
  const plainBoxKind =
    plain &&
    instance.kind === NodeKind.box &&
    !specialBoxTags.has(dom.tag) &&
    hasNoKeys(instance.props)
      ? classifyPlainProps(dom.props)
      : 0
  const plainBox = plainBoxKind !== 0
  const plainText =
    plain &&
    dom.tag === '#text' &&
    instance.kind === NodeKind.text &&
    hasNoKeys(dom.props) &&
    hasOnlyChildrenString(instance.props)
  const packed =
    !!dom && txn.packsCssCreation && parentNode < 0 && (plainBox || plainText)
  // svg shape styles belong to the vector's cascade, outside the layout tree
  instance.node =
    packed && dom
      ? txn.createCssNode(
          instance.kind,
          dom.tag,
          dom.props,
          dom.tag === '#text' ? textOf(instance.props.children) : undefined,
          parentNode,
          previousNode,
          plainText || plainBoxKind === 1,
        )
      : txn.create(instance.kind, detached === 'root' || !!instance.svgFacts)
  container.nodes.set(instance.node, instance)
  if (native && dom?.tag === 'svg') instance.svgStyleReference = ++native.nextVectorStyle
  if (packed && dom) {
    instance.seedTemplateCSS(dom.props)
    if (plainBoxKind === 2 && txn.payload.listen)
      instance.reactListen = txn.payload.listen
  } else instance.syncCSS(txn)
  const shape = instance.props.svgShape
  if (native && shape?.tag && instance.svgFacts) {
    const reference = ++native.nextVectorStyle
    shape.styleReference = reference
    txn.setCssElement(
      instance.node,
      shape.tag,
      instance.svgFacts,
      undefined,
      false,
      reference,
    )
    if (includeControlAncestors) markDOMControl(instance, true)
    txn.setStyle(instance.node, DISPLAY_NONE_RECORD, true)
    container.pending.add(instance)
  } else if (packed || plainBox) {
    if (includeControlAncestors) markDOMControl(instance, true)
    else if (dom?.tag === 'button' && container.core.configureButton)
      container.domControls.add(instance)
    container.pending.add(instance)
    if (instance.parent instanceof PeachInstance && instance.parent.props.onChildFrame)
      txn.observe(instance.node, Observe.frame)
  } else {
    markDOMControl(instance, includeControlAncestors)
    const props = dom ? nativeDOMProps(instance, dom) : instance.props
    applyProps(container, txn, instance, null, props)
  }
  if (
    instance.offscreen &&
    !instance.props.svgShape &&
    instance.rnStyleFacts === undefined
  )
    txn.setStyle(instance.node, styleRecord([display(instance, true)]))
  if (retainActivityBackings && instance.offscreen)
    txn.setActivityVisibility(instance.node, true)
  if (detached) return
  let sibling = NODE_NONE
  for (const child of instance.mounted) {
    if (child.props.svgShape && !(native && child.svgFacts)) continue
    const target = livePortalTarget(child.props.portalTarget)
    child.placedPortalTarget = target
    // the parent walk already marked the controls above this child.
    const tree = child.preparedTree
    if (tree?.root !== child || !tree.intact) {
      if (
        materialize(
          container,
          txn,
          child,
          false,
          undefined,
          target ? NODE_NONE : instance.node,
          target ? NODE_NONE : sibling,
        )
      ) {
        sibling = child.node
        continue
      }
    }
    if (child.svgFacts || child.presentation) continue
    txn.insert(
      target?.node ?? instance.node,
      child.node,
      NODE_NONE,
      target ? NODE_NONE : sibling,
    )
    if (!target) sibling = child.node
  }
  if (instance.presentation) {
    const { anchor, contentBox, outsidePress } = instance.presentation
    if (outsidePress) txn.insert(anchor.node, outsidePress.node, NODE_NONE, NODE_NONE)
    if (contentBox)
      txn.insert(anchor.node, contentBox.node, NODE_NONE, outsidePress?.node ?? NODE_NONE)
    txn.insert((contentBox ?? anchor).node, instance.node, NODE_NONE, NODE_NONE)
  }
  return !!packed
}

type NativeContent = {
  release: (node: PeachNode) => void
  deferred: boolean
}

type NativeRetirement = {
  content?: Map<PeachNode, NativeContent>
  nodes: PeachNode[]
  detachable: boolean
}

// React removes only the top of a deleted tree; a release orphans its
// children, so each one is released too
function release(
  container: Container,
  txn: Commit,
  instance: PeachInstance,
  retiredOwner?: PeachInstance,
  retirement?: NativeRetirement,
) {
  if (instance.props.svgShape && instance.node === NODE_NONE) return
  if (retiredOwner) {
    const tree = instance.preparedTree
    if (
      tree?.owner === retiredOwner &&
      tree.root === instance &&
      retirePreparedTree(txn, tree)
    )
      return
  }
  if (container.retained.size)
    for (const [child, removeNow] of container.retained)
      if (child.parent === instance) removeNow()
  for (const child of instance.mounted)
    release(container, txn, child, retiredOwner, retirement)
  releaseInstance(container, txn, instance, retirement)
}

function releaseInstance(
  container: Container,
  txn: Commit,
  instance: PeachInstance,
  retirement?: NativeRetirement,
) {
  // svg style nodes are separate from the mounted branch.
  if (instance.svgFacts) retirement = undefined
  if (
    retirement?.detachable &&
    (!instance.dom ||
      instance.node <= NODE_NONE ||
      instance.placedPortalTarget ||
      instance.presentation ||
      instance.details ||
      instance.nativeContainer ||
      instance.beforeRemove ||
      (instance.kind !== NodeKind.box &&
        instance.kind !== NodeKind.text &&
        instance.dom.tag !== 'svg') ||
      instance.dom.tag === 'style' ||
      instance.dom.tag === 'select' ||
      instance.dom.tag === 'canvas' ||
      isDOMInput(instance.dom.tag))
  )
    retirement.detachable = false
  instance.preparedTree = undefined
  if (hasPreparedBranches) preparedBranchOwners.delete(instance)
  releaseAnimations(instance)
  if (container.pending.size) container.pending.delete(instance)
  if (container.domControls.size) container.domControls.delete(instance)
  container.pointers?.removed(instance)
  if (instance.props.svgRoot) container.dirtyVectors.delete(instance)
  if (instance.details) {
    const { header } = instance.details
    if (header) {
      container.core.clearDOMControl?.(header.node)
      release(container, txn, header, undefined, retirement)
    }
    instance.details = undefined
  }
  if (instance.presentation) {
    instance.presentation.removeBack?.()
    container.presentationAnchors.delete(instance.presentation.anchor)
    container.core.clearPresentation?.(instance.presentation.anchor.node)
    release(container, txn, instance.presentation.anchor, undefined, retirement)
    if (instance.presentation.contentBox)
      release(container, txn, instance.presentation.contentBox, undefined, retirement)
    if (instance.presentation.outsidePress)
      release(container, txn, instance.presentation.outsidePress, undefined, retirement)
    instance.presentation = undefined
  }
  if (instance.dom?.tag === 'style') container.stylesheetDirty = true
  forgetDOMControlName(instance)
  if (instance.dom?.tag === 'select') releaseDOMSelect(instance)
  if (isDOMInput(instance.dom?.tag)) releaseDOMInput(instance)
  if (instance.valueBindings) {
    for (const binding of instance.valueBindings.values()) binding.detach()
    instance.valueBindings.clear()
  }
  if (instance.rnStyleSources) {
    for (const unsubscribe of instance.rnStyleSources.values()) unsubscribe()
    instance.rnStyleSources.clear()
  }
  instance.video?.detach()
  if (instance.dom?.tag === 'canvas') instance.releaseCanvas()
  if (instance.nativeContainer) container.core.releaseNativeContainer?.(instance.node)
  if (retirement) {
    retirement.nodes.push(instance.node)
    if (instance.nativeContent) {
      const content = (retirement.content ??= new Map())
      content.set(instance.node, instance.nativeContent)
    }
  } else txn.release(instance.node)
  container.nodes.delete(instance.node)
  if (container.scrolling?.size) container.scrolling.delete(instance.node)
  if (container.gesturing?.size) {
    container.gesturing.delete(instance.recognizer)
    container.gesturing.delete(`${instance.node}:${DOM_TAP}`)
    container.gesturing.delete(`${instance.node}:${DOM_LONG_PRESS}`)
  }
  instance.setDocumentId('')
  // held refs and observers can outlive the native handle.
  instance.node = NODE_NONE
  instance.placedPortalTarget = undefined
  if (markResizeTarget(instance)) container.core.requestFrame?.()
}

const detachedNodesPerCommit = 8

function enqueueDetachedRetirement(
  container: Container,
  scheduler: RuntimeScheduler,
  retire: (limit: number) => boolean,
) {
  const pending = (container.detachedRetirements ??= [])
  pending.push(retire)
  if (pending.length > 1) return
  const drain: Work = () => {
    const deadline = performance.now() + 1
    do {
      const next = pending[0]
      if (!next) return
      if (!next(detachedNodesPerCommit)) pending.shift()
    } while (
      pending.length &&
      performance.now() < deadline &&
      !scheduler.shouldYield(false)
    )
    if (pending.length) return drain
  }
  scheduler.schedule(drain)
}

const detachedProps = new Set([
  'children',
  'hiddenDisplay',
  'paragraph',
  'ref',
  'rnStyle',
  'source',
  'style',
  'testID',
])
const preparedBranchOwners = new WeakMap<PeachInstance, Map<PeachInstance, () => void>>()
let hasPreparedBranches = false
type PreparedTree = {
  root: PeachInstance
  owner: PeachInstance
  intact: boolean
}
type DetachedEntry = {
  instance: PeachInstance
  parent?: PeachInstance
  previous?: PeachInstance
}

function hasStaticDetachedStyle(props: Props) {
  if (props.rnStyle === undefined) return true
  const { bindings, sources } = resolveRnStyle(props.rnStyle)
  return !bindings?.length && !sources?.length
}

function invalidatePreparedTree(instance: Parent) {
  const tree = instance instanceof PeachInstance && instance.preparedTree
  if (!tree || !tree.intact) return
  tree.intact = false
  preparedBranchOwners.get(tree.owner)?.delete(tree.root)
}

function retirePreparedTree(txn: Commit, tree: PreparedTree) {
  const retirements = preparedBranchOwners.get(tree.owner)
  if (!retirements) return false
  const discard = retirements.get(tree.root)
  if (!discard) return false
  retirements.delete(tree.root)
  txn.remove(tree.root.node, true)
  discard()
  return true
}

function prepareDetachedTree(
  root: PeachInstance,
  scheduler: RuntimeScheduler,
  hidden: boolean,
): DetachedHostTree {
  const preparations: DetachedHostTree[] = []

  function* prepareBranch(nodes: DetachedEntry[]) {
    if (nodes.length < detachedNodesPerCommit) return
    const branch = prepareDetachedBranch(
      nodes,
      scheduler,
      hidden,
      nodes[0]!.instance === root ? undefined : root,
    )
    preparations.push(branch)
    yield* branch.prepare()
  }

  function* prepare(): HostPreparation {
    if (!root.container.core.applyCommit) return
    const candidates: (DetachedEntry & {
      parentIndex: number
      size: number
      branch?: DetachedEntry[]
    })[] = [{ instance: root, parentIndex: -1, size: 0 }]
    let allEligible = true
    for (let index = 0; index < candidates.length; index++) {
      const entry = candidates[index]!
      const { instance } = entry
      if (instance.node !== NODE_NONE) return
      if (
        root.container.nativeCSS &&
        instance.dom &&
        staticTemplates.has(instance.dom.props)
      ) {
        allEligible = false
        yield
        continue
      }
      const eligible =
        !instance.dom &&
        (instance.kind === NodeKind.box ||
          instance.kind === NodeKind.text ||
          instance.kind === NodeKind.image) &&
        Object.keys(instance.props).every((key) => detachedProps.has(key)) &&
        !instance.props.style?.some(isStyleBinding) &&
        !isValue(instance.props.children) &&
        hasStaticDetachedStyle(instance.props)
      entry.size = eligible ? 1 : 0
      if (!eligible) allEligible = false
      let previous: PeachInstance | undefined
      for (const child of instance.mounted) {
        candidates.push({
          instance: child,
          parent: instance,
          previous,
          parentIndex: index,
          size: 0,
        })
        previous = child
        yield
      }
      yield
    }
    if (allEligible) {
      yield* prepareBranch(candidates)
      return
    }
    for (let index = candidates.length - 1; index > 0; index--) {
      const entry = candidates[index]!
      const parent = candidates[entry.parentIndex]!
      if (!entry.size) parent.size = 0
      else if (parent.size) parent.size += entry.size
      yield
    }
    const branches: DetachedEntry[][] = []
    for (const entry of candidates) {
      const parent = candidates[entry.parentIndex]
      if (parent?.branch) {
        entry.branch = parent.branch
        parent.branch.push(entry)
      } else if (!parent?.size && entry.size >= detachedNodesPerCommit) {
        entry.branch = [{ instance: entry.instance }]
        branches.push(entry.branch)
      }
      yield
    }
    for (const nodes of branches) yield* prepareBranch(nodes)
  }

  return {
    prepare,
    discard() {
      preparedBranchOwners.delete(root)
      for (const branch of preparations) branch.discard()
    },
  }
}

function prepareDetachedBranch(
  nodes: DetachedEntry[],
  scheduler: RuntimeScheduler,
  hidden: boolean,
  owner?: PeachInstance,
): DetachedHostTree {
  const root = nodes[0]!.instance
  const { container } = root
  let prepared = 0
  let queued = false
  const tree: PreparedTree = { root, owner: owner ?? root, intact: true }

  function* prepare(): HostPreparation {
    if (hidden && !owner) root.offscreen = true
    yield 'native'
    while (prepared < nodes.length) {
      const count = Math.min(detachedNodesPerCommit, nodes.length - prepared)
      if (container.core.prepareCommitSlots?.(count) === false) {
        yield 'native'
        continue
      }
      const txn = transaction(container)
      const start = performance.now()
      const first = prepared
      const end = prepared + count
      try {
        do {
          const { instance, parent, previous } = nodes[prepared++]!
          materialize(container, txn, instance, false, parent ? 'child' : 'root')
          instance.preparedTree = tree
          if (parent)
            txn.insert(parent.node, instance.node, NODE_NONE, previous?.node ?? NODE_NONE)
        } while (prepared < end && performance.now() - start < 0.65)
        flushCoreCommit(container)
      } catch (error) {
        for (let index = first; index < prepared; index++) {
          const { instance } = nodes[index]!
          if (instance.node >= NODE_NONE) continue
          container.pending.delete(instance)
          container.nodes.delete(instance.node)
          instance.node = NODE_NONE
          instance.preparedTree = undefined
        }
        container.resources.clear()
        if (container.txn === txn) container.txn = null
        throw error
      }
      yield 'native'
    }
    while (container.core.prepareCommitSlots?.(0) === false) yield 'native'
    let retirements = preparedBranchOwners.get(tree.owner)
    if (!retirements) {
      hasPreparedBranches = true
      preparedBranchOwners.set(tree.owner, (retirements = new Map()))
    }
    retirements.set(root, discard)
  }

  function retire(limit: number) {
    if (!prepared) return false
    const txn = transaction(container)
    const end = Math.max(0, prepared - limit)
    while (prepared > end) {
      const { instance } = nodes[--prepared]!
      if (instance.node > NODE_NONE) releaseInstance(container, txn, instance)
    }
    flushCoreCommit(container)
    return prepared > 0
  }

  function discard() {
    if (!prepared || queued) return
    if (container.unmounting) {
      retire(prepared)
      return
    }
    queued = true
    enqueueDetachedRetirement(container, scheduler, retire)
  }

  return { prepare, discard }
}

function markVector(instance: PeachInstance) {
  let parent = instance.parent
  while (parent instanceof PeachInstance) {
    if (parent.props.svgRoot) {
      parent.container.dirtyVectors.add(parent)
      return
    }
    parent = parent.parent
  }
}

function vectorChildren(
  instance: PeachInstance,
  place?: (node: PeachNode, reference: number, parent: number, index: number) => void,
): SvgNode[] {
  const nodes: SvgNode[] = []
  const visit = (
    parent: PeachInstance,
    out: SvgNode[] | undefined,
    parentReference: number | undefined,
  ) => {
    const children = parent.mounted
    for (let index = 0; index < children.length; index++) {
      const child = children[index]!
      const shape = child.props.svgShape
      if (!shape) continue
      const reference = parentReference && shape.styleReference
      if (place && parentReference && reference)
        place(child.node, reference, parentReference, index)
      const hasChildren = child.mounted.length > 0
      let descendants: SvgNode[] | undefined
      if (out && !child.offscreen) {
        descendants = hasChildren ? [] : EMPTY_SVG_CHILDREN
        out.push({ ...shape, children: descendants })
      }
      if (hasChildren && (descendants || reference))
        visit(child, descendants, reference || undefined)
    }
  }
  visit(instance, nodes, place && instance.svgStyleReference)
  return nodes
}

function markContainerHost(instance: PeachInstance) {
  const owner =
    instance.host && containerHosts.has(instance.host.type) ? instance : instance.parent
  if (owner instanceof PeachInstance && owner.host && containerHosts.has(owner.host.type))
    instance.container.dirtyContainerHosts.add(owner)
}

function markChildrenChanged(container: Container, parent: Parent) {
  if (parent.presents) container.presenters.add(parent)
  if (
    parent instanceof PeachInstance &&
    parent.host &&
    containerHosts.has(parent.host.type)
  )
    container.dirtyContainerHosts.add(parent)
}

function containerHostChildren(instance: PeachInstance): ContainerHostChild[] {
  return instance.mounted.map((child) => ({
    node: child.node,
    type: child.host?.type,
    props: child.host?.props ?? child.props,
  }))
}

// written after the commit so the record names its children's resolved nodes; a
// changed record opens the next pass's transaction
function writeContainerHost(container: Container, instance: PeachInstance) {
  const host = instance.host && containerHosts.get(instance.host.type)
  if (!instance.host || !host || container.nodes.get(instance.node) !== instance) return
  const payload = host.record(instance.host.props, containerHostChildren(instance))
  const previous = instance.props.nativeContainer
  if (previous && sameRecord(previous.payload, payload)) return
  instance.props = {
    ...instance.props,
    nativeContainer: {
      kind: host.kind,
      payload,
      onEvent:
        previous?.onEvent ??
        ((event) => {
          if (instance.host)
            host.event(instance.host.props, containerHostChildren(instance), event)
        }),
    },
  }
  container.pending.add(instance)
  transaction(container)
}

function markContainsStyle(node: PeachInstance) {
  for (
    let current: Parent | null = node;
    current instanceof PeachInstance;
    current = current.parent
  ) {
    if (current.containsStyle) return
    current.containsStyle = true
  }
}

function place(
  container: Container,
  parent: Parent,
  child: PeachInstance,
  before: PeachInstance | null,
) {
  markChildrenChanged(container, parent)
  const publishingPreparedTree = !child.parent && child.preparedTree?.intact
  invalidatePreparedTree(parent)
  if (child.parent) invalidatePreparedTree(child)
  const at = child.parent === parent ? parent.mounted.indexOf(child) : -1
  if (at >= 0) {
    recordChildListMutation(parent, child, at, 'remove')
    parent.mounted.splice(at, 1)
  }
  child.parent = parent
  const beforeIndex = before ? parent.mounted.indexOf(before) : parent.mounted.length
  const index = beforeIndex >= 0 ? beforeIndex : Math.max(0, parent.mounted.length - 1)
  if (before) parent.mounted.splice(index, 0, child)
  else parent.mounted.push(child)
  if (child.containsStyle && parent instanceof PeachInstance) markContainsStyle(parent)
  if (parent instanceof PeachInstance) notifyHostChildren(parent)
  recordChildListMutation(parent, child, index, 'add')
  if (child.props.svgShape) {
    markVector(child)
    if (child.svgFacts && child.node === NODE_NONE)
      materialize(container, transaction(container), child)
    return
  }
  const txn = transaction(container)
  child.placedPortalTarget = livePortalTarget(child.props.portalTarget)
  if (child.node === NODE_NONE) {
    materialize(container, txn, child)
  } else {
    if (container.nativeCSS && !publishingPreparedTree && child.containsStyle)
      container.stylesheetDirty = true
    txn.observe(child.node, observed(child.props, parent, child))
    markDOMControl(child)
  }
  syncDomRoute(txn, child)
  if (!child.presentation) placeNativeChild(txn, parent, child, index)
}

function placeNativeChild(
  txn: Commit,
  parent: Parent,
  child: PeachInstance,
  index: number,
) {
  const portal = child.placedPortalTarget
  txn.insert(
    portal?.node ?? parent.node,
    child.node,
    nativeSibling(parent.mounted, index, 1, portal) ?? NODE_NONE,
    nativeSibling(parent.mounted, index, -1, portal) ??
      (!portal && parent instanceof PeachInstance
        ? parent.details?.header?.node
        : undefined) ??
      NODE_NONE,
  )
}

function nativeSibling(
  children: PeachInstance[],
  from: number,
  step: 1 | -1,
  portal?: PeachInstance,
) {
  for (let index = from + step; index >= 0 && index < children.length; index += step) {
    const child = children[index]!
    if (!child.presentation && child.placedPortalTarget === portal) return child.node
  }
}

function remove(
  container: Container,
  parent: Parent,
  child: PeachInstance,
  index = parent.mounted.indexOf(child),
) {
  // textContent can detach a child before react retires it
  if (index < 0) return
  markChildrenChanged(container, parent)
  container.dirtyContainerHosts.delete(child)
  invalidatePreparedTree(parent)
  recordChildListMutation(parent, child, index, 'remove')
  parent.mounted.splice(index, 1)
  if (parent instanceof PeachInstance) notifyHostChildren(parent)
  if (child.props.svgShape) {
    markVector(child)
    if (child.node === NODE_NONE) {
      child.parent = null
      return
    }
  }
  markDOMControl(parent)
  let removed = false
  const removeNow = () => {
    if (removed) return
    removed = true
    container.retained.delete(child)
    const standalone = !container.committing && container.txn === null
    const txn = transaction(container)
    const tree =
      !container.unmounting &&
      (child.offscreen || !container.retained.size) &&
      child.preparedTree
    if (
      !(
        tree &&
        tree.root === child &&
        tree.owner === child &&
        retirePreparedTree(txn, tree)
      )
    ) {
      const retireBranches =
        child.offscreen && !container.unmounting && preparedBranchOwners.has(child)
      const nativeRoot = child.node
      const retirement: NativeRetirement | undefined =
        (process.env.ONE_PLATFORM === 'ios' || process.env.ONE_PLATFORM === 'android') &&
        container.core.applyCommit &&
        child.dom &&
        child.mounted.length > 0 &&
        nativeRoot > NODE_NONE &&
        !child.offscreen &&
        !container.unmounting &&
        !container.retained.size
          ? { nodes: [], detachable: true }
          : undefined
      release(container, txn, child, retireBranches ? child : undefined, retirement)
      if (retirement) {
        const { nodes, detachable, content } = retirement
        if (detachable && nodes.length >= detachedNodesPerCommit) {
          txn.remove(nativeRoot, true)
          if (content) for (const value of content.values()) value.deferred = true
          let released = 0
          const scheduler = runtimeScheduler(globalThis.nativeRuntimeScheduler)
          enqueueDetachedRetirement(container, scheduler, (limit) => {
            const releaseTxn = transaction(container)
            const end = Math.min(released + limit, nodes.length)
            while (released < end) {
              const node = nodes[released++]!
              content?.get(node)?.release(node)
              releaseTxn.release(node)
            }
            flushCoreCommit(container)
            return released < nodes.length
          })
        } else {
          for (const node of nodes) txn.release(node)
        }
      }
    }
    child.parent = null
    if (standalone) flushCoreCommit(container)
  }
  if (!container.unmounting && child.beforeRemove) {
    container.retained.set(child, removeNow)
    if (child.beforeRemove(removeNow)) return
  }
  removeNow()
}

function recordChildListMutation(
  parent: Parent,
  child: PeachInstance,
  index: number,
  kind: 'add' | 'remove',
) {
  if (!child.dom) return
  const target = parent instanceof PeachInstance ? parent : domDocument
  if (kind === 'remove') transferRegistrations(target, child)
  recordMutation(
    target,
    'childList',
    null,
    null,
    parent.mounted[index - 1] ?? null,
    parent.mounted[index + 1] ?? null,
    kind === 'add' ? child : undefined,
    kind === 'remove' ? child : undefined,
  )
}

const hostChildrenObservers = new WeakMap<PeachInstance, () => void>()

export function observeHostChildren(instance: PeachInstance, notify: () => void) {
  hostChildrenObservers.set(instance, notify)
  return () => {
    hostChildrenObservers.delete(instance)
  }
}

function notifyHostChildren(instance: PeachInstance) {
  const notify = hostChildrenObservers.get(instance)
  if (notify)
    queueMicrotask(() => {
      if (hostChildrenObservers.get(instance) === notify) notify()
    })
}

function display(instance: PeachInstance, hidden: boolean, props = instance.props) {
  const own = props.style?.find((entry) => entry.field === DISPLAY.field)
  if (instance.disclosureHidden) return DISPLAY
  if (hidden) {
    const custom = props.hiddenDisplay
    return typeof custom === 'string'
      ? style.ordinal('display', custom)
      : (custom ?? DISPLAY)
  }
  return own && !isStyleBinding(own) ? own : style.unset('display')
}

function flushCoreCommit(container: Container) {
  if (!container.core.resizeBox) markResizeCommit(container.core)
  do {
    refreshStylesheets(container)
    for (const instance of container.domControls) {
      if (instance.dom?.tag === 'details') prepareDetails(instance)
      else if (instance.presentation) preparePresentation(instance)
    }
    placePresentations(container)
    // details join their groups once the commit's tree is in place, in order;
    // an open one joining a group with one open already closes
    for (const instance of container.domControls) {
      const state = instance.details
      if (!state?.joining) continue
      state.joining = false
      if (state.open && detailsGroup(instance).length) {
        setDetailsOpen(instance, false)
        prepareDetails(instance)
      }
    }
    for (const instance of container.dirtyVectors) {
      const root = instance.props.svgRoot
      if (!root) continue
      const txn =
        container.nativeCSS && instance.svgStyleReference
          ? transaction(container)
          : undefined
      const nodes = vectorChildren(
        instance,
        txn
          ? (node, reference, parent, index) =>
              txn.placeCssSvg(node, reference, parent, index)
          : undefined,
      )
      const bytes = root(nodes)
      const svg = instance.dom?.svg
      const previous = svg?.bytes
      if (previous !== undefined && sameRecord(bytes, previous)) continue
      if (svg) svg.bytes = bytes
      transaction(container).setVector(instance.node, bytes)
    }
    container.dirtyVectors.clear()
    const txn = container.txn
    container.txn = null
    if (txn) {
      if (
        container.core.registerPresentationBack &&
        !container.core.configurePresentation
      )
        syncTopLayerAccessibility(container, txn)
      for (const resource of container.resources.values()) txn.resourceRelease(resource)
      container.resources.clear()
      if (container.core.queueNativeContainer) {
        for (const instance of container.pending) {
          const spec = instance.props.nativeContainer
          if (
            spec &&
            spec !== instance.nativeContainer &&
            container.nodes.get(instance.node) === instance
          )
            container.core.queueNativeContainer(
              txn,
              instance.node,
              spec,
              instance.nativeContainer,
            )
        }
      }
      container.coreCommitting = true
      try {
        txn.commit()
      } finally {
        container.coreCommitting = false
      }
      // layout effects run before the first microtask, and the renders they ask for before the second
      if (txn.creates && container.nativeCSS)
        queueMicrotask(() =>
          queueMicrotask(() => {
            container.seen = true
          }),
        )
      const css = container.nativeCSS
      if (css?.adoptHtml) {
        css.adoptHtml()
        css.adoptHtml = undefined
      }
      if (container.hover !== undefined) container.hover = txn.recognizer(container.hover)
      let needsBindings = false
      for (const route of container.unnamedRoutes) {
        route.parent = txn.node(route.parent)
        route.owner = txn.node(route.owner)
        route.after = txn.node(route.after)
      }
      container.unnamedRoutes.length = 0
      for (const instance of container.pending) {
        const { node, recognizer, resource } = instance
        if (node < 0) {
          instance.node = txn.node(node)
          if (container.nodes.get(node) === instance) {
            container.nodes.delete(node)
            container.nodes.set(instance.node, instance)
          }
        }
        if (recognizer < 0) instance.recognizer = txn.recognizer(recognizer)
        if (resource < 0) instance.resource = txn.resource(resource)
        if (
          !needsBindings &&
          (instance.valueBindings ||
            instance.props.style !== undefined ||
            instance.props.styleBindings !== undefined ||
            instance.rnStyleBindings !== undefined ||
            (typeof instance.props.children === 'object' &&
              instance.props.children !== null))
        )
          needsBindings = true
        // the native host needs the control once this node enters its parent’s child list.
        const spec = instance.props.nativeContainer
        const previousSpec = instance.nativeContainer
        if (spec === previousSpec || container.nodes.get(instance.node) !== instance)
          continue
        if (spec)
          container.core.observeNativeContainer?.(
            instance.node,
            spec,
            previousSpec,
            ancestors(instance).find((ancestor) => ancestor.props.nativeContainer)
              ?.node ?? null,
          )
        else container.core.releaseNativeContainer?.(instance.node)
        instance.nativeContainer = spec
      }
      if (needsBindings)
        batchBindings(container.core, (begin) => {
          for (const instance of container.pending)
            reconcileValueBindings(instance, begin)
        })
      container.pending.clear()
      container.spareTxn = txn
    }
    // a host React created inside a subtree it has not placed yet waits for its node
    for (const instance of container.dirtyContainerHosts) {
      if (instance.node === NODE_NONE) continue
      container.dirtyContainerHosts.delete(instance)
      writeContainerHost(container, instance)
    }
    for (const instance of renamedDOMControls(container))
      container.domControls.add(instance)
    container.coreCommitting = true
    try {
      commitDOMInputs(container, configureDOMInput, (configure) => {
        for (const instance of container.domControls) {
          configureDOMButton(instance)
          if (!isDOMInput(instance.dom?.tag)) continue
          if (commitDOMChecked(instance)) uncheckRadioGroup(instance, configure)
          configure(instance)
        }
      })
    } finally {
      container.coreCommitting = false
    }
    for (const instance of container.domControls) {
      const change = () => dispatchDOMValue(instance)
      if (instance.dom?.tag === 'progress')
        container.core.configureProgress?.(instance.node, {
          ...domProgress(instance),
          ...domControlName(instance),
        })
      else if (instance.dom?.tag === 'details') commitDetails(instance)
      else if (instance.presentation) commitPresentation(instance)
      else if (instance.dom?.tag === 'select') commitDOMSelect(instance, change)
    }
    container.domControls.clear()
    if (container.focusChanges.length)
      for (const change of container.focusChanges.splice(0))
        dispatchFocusChange(container, change, true)
  } while (container.txn)
  container.core.flushNativeContainerUpdates?.()
}

const DISPLAY = style.ordinal('display', 'none')
const DISPLAY_NONE_RECORD = styleRecord([DISPLAY])
const retainActivityBackings = process.env.ONE_PLATFORM === 'ios'
const FILTER_FIELD = styleField('filter')
const BACKDROP_FILTER_FIELD = styleField('backdropFilter')
const LINE_BREAK = style.ordinal('whiteSpace', 'pre-line')
const PRESENTATION_ANCHOR = [
  style.ordinal('position', 'absolute'),
  style.point('left', 0),
  style.point('top', 0),
  style.point('width', 0),
  style.point('height', 0),
]
const PRESENTATION_CONTENT = [
  style.ordinal('position', 'absolute'),
  style.point('left', 0),
  style.point('top', 0),
]
const POPOVER_CONTENT = [
  ...PRESENTATION_CONTENT,
  style.ordinal('alignItems', 'flex-start'),
]
// placed as a browser places a dialog, except in the sheet uikit presents
const DIALOG_CONTENT =
  process.env.ONE_PLATFORM === 'ios'
    ? PRESENTATION_CONTENT
    : [
        style.ordinal('position', 'relative'),
        style.auto('marginTop'),
        style.auto('marginRight'),
        style.auto('marginBottom'),
        style.auto('marginLeft'),
      ]
const TOP_LAYER_DISMISS = [
  ...PRESENTATION_CONTENT,
  style.percent('width', 100),
  style.percent('height', 100),
  style.ordinal('pointerEvents', 'none'),
]
const ROOT_STYLE = [style.number('flex', 1)]
const ROOT_BLOCK = style.ordinal('display', 'block')
const ROOT_CSS: Record<'document' | 'native', ElementFacts> = {
  document: {},
  native: { style: { display: 'flex', flexDirection: 'column', margin: 0, padding: 0 } },
}

// the viewport has an html style record. the visible page box belongs to body.
const HTML_INHERITED = new Set(
  'border-collapse border-spacing caption-side color-scheme cursor font font-family font-size font-style font-variant font-variant-caps font-variant-numeric font-variation-settings font-weight hyphens image-rendering letter-spacing line-height list-style list-style-position list-style-type overflow-wrap pointer-events text-align text-align-last text-size-adjust text-transform text-underline-offset text-wrap text-wrap-mode text-wrap-style visibility white-space word-break word-spacing word-wrap -webkit-font-smoothing -webkit-text-size-adjust'.split(
    ' ',
  ),
)
const inheritsFromHtml = (property: string) =>
  property.startsWith('--') || HTML_INHERITED.has(property)

// preserve the root font for em and lh lengths painted on the body box
const HTML_LENGTH =
  /url\([^)]*\)|"[^"]*"|'[^']*'|(?<![\w#-])([+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)(em|lh)\b/gi

function syncRootCSS(container: Container, blockRoot: boolean) {
  const css = container.nativeCSS
  if (!css) return
  const base = blockRoot ? ROOT_CSS.document : ROOT_CSS.native
  const body = css.documentBody
    ? {
        ...base,
        ...css.documentBody,
        inlineStyle: new Map([
          ...reactInlineStyle(base.style),
          ...(css.documentBody.inlineStyle ?? []),
        ]),
      }
    : base
  const first = !css.body
  const txn = transaction(container)
  txn.setCssElement(container.root.node, 'body', body, css.body, first)
  if (first && container.rootKeys)
    txn.appendCss(container.root.node, txn.payload.state(FocusFlag.keys))
  css.body = body
}

// the viewport sits above <html>, outside the cascade that marks css scroll containers.
const DOCUMENT_VIEWPORT = [style.percent('height', 100), style.number('_cssLayout', 1)]

// react's typings leave out the renderer slots createContext fills
const transitionContext = createContext(null)
const isRendererContext = (value: object): value is Reconciler.ReactContext<null> =>
  '_currentValue' in value && '_currentValue2' in value && '_threadCount' in value
if (!isRendererContext(transitionContext))
  throw new Error('react context lacks renderer slots')

const ConcurrentRoot = 1
const DefaultEventPriority = 32
const DiscreteEventPriority = 2
const NoEventPriority = 0

let priority: number = NoEventPriority

export function runWithDiscreteEventPriority<T>(callback: () => T, input = true): T {
  const previous = priority
  priority = DiscreteEventPriority
  try {
    const result = input && oneRenderer ? runWithInput(callback) : callback()
    if (previous === NoEventPriority) flushValues()
    return result
  } finally {
    priority = previous
  }
}

function runDiscreteSync<T>(callback: () => T): T {
  try {
    return runWithDiscreteEventPriority(callback, false)
  } finally {
    flushSyncWork()
  }
}

export function flushSyncWork() {
  stockReconciler?.flushSyncWork()
  oneRenderer?.flushSyncWork()
}

// only apps importing react-dom load its dispatcher
let hasReactDOMPriority = () => false
export function connectReactDOM(join: (flush: () => boolean) => () => boolean) {
  hasReactDOMPriority = join(() => {
    if (workDepth > 0 || stockReconciler?.flushSyncWork()) return true
    oneRenderer?.flushSyncWork()
    return false
  })
}

export function flushDOMUpdates(callback: () => void) {
  const run = () =>
    stockReconciler ? stockReconciler.flushSyncFromReconciler(callback) : callback()
  if (oneRenderer) oneRenderer.flushSync(run)
  else run()
}

const ROOT_CONTEXT = {}
const TEXT_CONTEXT = {}
const BOX_CONTEXT = {}
const SVG_CONTEXT = {}
const DOM_SVG_CONTEXT = {}

function svgMotion(props?: RenderProps) {
  return props && 'motion' in props ? props.motion : undefined
}

function coreProps(props: RenderProps): props is Props {
  return props.style === undefined || Array.isArray(props.style)
}

function directText(type: string, props: RenderProps) {
  if (!staticTemplateTags.has(type)) return
  const { children } = props
  if (typeof children === 'string') return children
  if (typeof children === 'number' || typeof children === 'bigint')
    return String(children)
}

function directTextNode(text: string, container: Container) {
  return new PeachInstance(NodeKind.text, { children: text }, container, {
    tag: '#text',
    props: {},
  })
}

function writeText(instance: PeachInstance, text: string) {
  invalidatePreparedTree(instance)
  if (instance.props.svgShape) return
  const previous = textOf(instance.props.children)
  instance.props = { ...instance.props, children: text }
  if (instance.node !== NODE_NONE)
    transaction(instance.container).setText(instance.node, text)
  if (instance.dom) recordMutation(instance, 'characterData', previous)
  markDOMControl(instance)
}

function updateDirectText(instance: PeachInstance, text: string) {
  const { container, directText: child } = instance
  if (!text && child) {
    instance.directText = undefined
    remove(container, instance, child)
  } else if (text && !child) {
    instance.directText = directTextNode(text, container)
    place(container, instance, instance.directText, null)
  } else if (child) {
    if (textOf(child.props.children) !== text) writeText(child, text)
  }
}

type PeachHostConfig = Reconciler.HostConfig<
  string,
  RenderProps,
  Container,
  PeachInstance,
  PeachInstance,
  never,
  never,
  PeachInstance,
  PeachInstance,
  PeachInstance,
  object,
  never,
  ReturnType<typeof setTimeout>,
  -1,
  null,
  null,
  null,
  never,
  never,
  never
>

const diagnosticsActive = () =>
  process.env.NODE_ENV === 'development'
    ? renderDiagnosticsActive()
    : globalThis.__oneProfilerActive === true

const reactHost = {
  createInstance(
    type: string,
    props: RenderProps,
    container: Container,
    context: object,
  ) {
    if (type === 'peach-svg-shape' && coreProps(props) && props.svgShape) {
      if (context !== SVG_CONTEXT)
        throw new Error(`${props.svgShape.kind} requires an SVG root`)
      return new PeachInstance(NodeKind.vector, props, container)
    }
    if (context === SVG_CONTEXT) throw new Error(`unsupported SVG host ${type}`)
    if (context === DOM_SVG_CONTEXT) {
      const shape = new PeachInstance(
        container.nativeCSS ? NodeKind.box : NodeKind.vector,
        {
          svgShape: domSvgShape(type, props),
          styleBindings: container.nativeCSS
            ? motionBindings(svgMotion(props), true)
            : undefined,
        },
        container,
      )
      if (container.nativeCSS) shape.svgFacts = props
      return shape
    }
    const host = containerHosts.get(type) ?? containerParts.get(type)
    if (host) {
      const instance = new PeachInstance(NodeKind.box, host.box(props), container)
      instance.host = { type, props }
      if (containerHosts.has(type)) container.dirtyContainerHosts.add(instance)
      return instance
    }
    const kind = hostKinds.get(type)
    if (kind !== undefined && coreProps(props))
      return new PeachInstance(kind, props, container)
    if (isDOMProps(type, props)) {
      if (!container.nativeCSS)
        throw new Error('intrinsic elements require the native CSS cascade')
      const domKind =
        type === 'br'
          ? NodeKind.text
          : type === 'svg'
            ? NodeKind.vector
            : isReplacedNode(type)
              ? NodeKind.image
              : type === 'textarea'
                ? NodeKind.leaf
                : NodeKind.box
      const Element = elementClasses.get(type)
      const dom = { tag: type, props }
      const instance = Element
        ? new Element(domKind, EMPTY_PROPS, container, dom)
        : new PeachInstance(domKind, EMPTY_PROPS, container, dom)
      const text = directText(type, props)
      if (text) {
        const child = directTextNode(text, container)
        child.parent = instance
        instance.directText = child
        instance.mounted.push(child)
      }
      return instance
    }
    throw new Error(`native host ${type} requires a core host adapter`)
  },
  createTextInstance(text: string, container: Container, context: object): PeachInstance {
    if (context === DOM_SVG_CONTEXT)
      return new PeachInstance(
        NodeKind.vector,
        { svgShape: { kind: 'defs', props: {} } },
        container,
      )
    if (context === BOX_CONTEXT || context === SVG_CONTEXT)
      throw new Error(`text "${text}" must render inside a Text`)
    const dom =
      context === TEXT_CONTEXT || !container.nativeCSS
        ? undefined
        : { tag: '#text', props: EMPTY_DOM_PROPS }
    return new PeachInstance(NodeKind.text, { children: text }, container, dom)
  },
  commitTextUpdate(instance: PeachInstance, _previous: string, next: string) {
    writeText(instance, next)
  },
  resetTextContent(instance: PeachInstance) {
    invalidatePreparedTree(instance)
    if (instance.dom && staticTemplateTags.has(instance.dom.tag))
      updateDirectText(instance, '')
    else transaction(instance.container).setText(instance.node, '')
  },
  appendInitialChild(parent: PeachInstance, child: PeachInstance) {
    parent.mounted.push(child)
    child.parent = parent
    if (child.containsStyle) markContainsStyle(parent)
  },
  // react dom focuses an autoFocus element once it mounts; it sets no autofocus attribute
  finalizeInitialChildren: (_instance: PeachInstance, type: string, props: RenderProps) =>
    domTag(type) && 'autoFocus' in props && !!props.autoFocus,
  commitMount(instance: PeachInstance) {
    instance.focus()
  },
  shouldSetTextContent: (type: string, props: RenderProps) =>
    type === 'style' ||
    type === 'textarea' ||
    isReplacedNode(type) ||
    directText(type, props) !== undefined ||
    (type === 'peach-text' && coreProps(props) && ownText(props.children)),
  getRootHostContext: () => ROOT_CONTEXT,
  getChildHostContext: (context: object, type: string) =>
    context === DOM_SVG_CONTEXT || type === 'svg'
      ? DOM_SVG_CONTEXT
      : type === 'peach-vector' || type === 'peach-svg-shape'
        ? SVG_CONTEXT
        : type === 'peach-text'
          ? TEXT_CONTEXT
          : domTag(type)
            ? ROOT_CONTEXT
            : BOX_CONTEXT,
  getPublicInstance: (instance: PeachInstance) => instance,
  prepareForCommit(container: Container) {
    container.committing = true
    if (globalThis.__oneProfilerActive) container.profilerCommitStart = performance.now()
    globalThis.__oneInternalReactCommit?.(true)
    return null
  },
  resetAfterCommit(container: Container) {
    container.commits++
    const { root } = container
    const blockRoot = root.mounted.length > 0 && root.mounted.every((child) => child.dom)
    const css = container.nativeCSS
    const base = blockRoot ? ROOT_CSS.document : ROOT_CSS.native
    if (css?.body && css.body.style !== base.style) syncRootCSS(container, blockRoot)
    if (container.blockRoot !== blockRoot) {
      container.blockRoot = blockRoot
      transaction(container).setStyle(
        root.node,
        styleRecord([blockRoot ? ROOT_BLOCK : style.unset('display')]),
      )
    }
    const documentRoot =
      blockRoot && root.mounted.some((child) => child.dom?.tag === 'html')
    if (container.documentRoot !== documentRoot) {
      container.documentRoot = documentRoot
      transaction(container).setStyle(
        root.node,
        styleRecord(
          documentRoot
            ? DOCUMENT_VIEWPORT
            : [style.unset('height'), style.unset('_cssLayout')],
        ),
      )
    }
    const profiling = Boolean(globalThis.__oneProfilerActive)
    const flushStart = profiling ? performance.now() : 0
    try {
      flushCoreCommit(container)
    } finally {
      container.committing = false
      globalThis.__oneInternalReactCommit?.(false)
      if (profiling) {
        const end = performance.now()
        const start = container.profilerCommitStart ?? flushStart
        container.profilerCommitStart = undefined
        const timing = {
          commit: container.commits,
          startMs: start,
          durationMs: Math.round((end - start) * 100) / 100,
          flushMs: Math.round((end - flushStart) * 100) / 100,
        }
        if (process.env.ONE_REACT_RUNTIME === 'one' || oneContainers.has(container)) {
          if (diagnosticsActive()) container.oneProfilerCommit = timing
          else recordProfilerCommit({ ...timing, components: [] })
        } else {
          recordProfilerCommit({
            ...timing,
            // react swaps current after resetAfterCommit
            components: collectCommittedComponents(
              container.fiberRoot?.current?.alternate,
            ),
          })
        }
      }
    }
  },
  appendChild(parent: PeachInstance, child: PeachInstance) {
    place(parent.container, parent, child, null)
  },
  insertBefore(parent: PeachInstance, child: PeachInstance, before: PeachInstance) {
    place(parent.container, parent, child, before)
  },
  removeChild(parent: PeachInstance, child: PeachInstance) {
    remove(parent.container, parent, child)
  },
  // from the end, so each child is found and spliced off without shifting the rest
  removeChildren(parent: PeachInstance, children: readonly PeachInstance[]) {
    for (let i = children.length - 1; i >= 0; i--)
      remove(
        parent.container,
        parent,
        children[i]!,
        parent.mounted.lastIndexOf(children[i]!),
      )
  },
  appendChildToContainer(container: Container, child: PeachInstance) {
    place(container, container.root, child, null)
  },
  insertInContainerBefore(
    container: Container,
    child: PeachInstance,
    before: PeachInstance,
  ) {
    place(container, container.root, child, before)
  },
  removeChildFromContainer(container: Container, child: PeachInstance) {
    remove(container, container.root, child)
  },
  commitUpdate(
    instance: PeachInstance,
    type: string,
    _previous: RenderProps,
    next: RenderProps,
  ) {
    const container = instance.container
    const host = instance.host && (containerHosts.get(type) ?? containerParts.get(type))
    if (instance.host && host) {
      instance.host = { type, props: next }
      markContainerHost(instance)
      next = { ...host.box(next), nativeContainer: instance.props.nativeContainer }
    }
    if (instance.dom) {
      if (!isDOMProps(type, next)) throw new Error(`invalid DOM update for ${type}`)
      const prior = instance.dom.props
      const props: DOMProps = next
      if (
        type !== 'style' &&
        type !== 'select' &&
        type !== 'details' &&
        type !== 'progress' &&
        !isDOMInput(type) &&
        !instance.presentation &&
        sameDOMProps(prior, props)
      ) {
        instance.dom.props = props
        instance.refreshUnchangedCSS(prior, props)
        return
      }
      const previousAttributes = observesMutation(instance, 'attributes')
        ? attributes(instance, instance.dom)
        : undefined
      reactWroteAttributes(instance, prior, props)
      instance.dom.props = props
      if (
        type === 'canvas' &&
        (prior.width !== props.width || prior.height !== props.height)
      )
        instance.resetCanvas()
      // react 19 also updates an autofocus element as it mounts; materialize applies its props
      if (instance.node === NODE_NONE) return
      const text = directText(type, props)
      if (text !== undefined) updateDirectText(instance, text)
      if (previousAttributes) {
        const updated = attributes(instance, instance.dom)
        for (const [name, oldValue] of previousAttributes)
          if (!updated.has(name)) recordMutation(instance, 'attributes', oldValue, name)
        for (const [name, value] of updated) {
          const oldValue = previousAttributes.get(name) ?? null
          if (oldValue !== value) recordMutation(instance, 'attributes', oldValue, name)
        }
      }
      if (container.nativeCSS && instance.dom.tag === 'style') {
        if (!!prior.peachStylesheet !== !!props.peachStylesheet)
          container.stylesheetDirty = true
        else if (!props.peachStylesheet && prior.children !== props.children)
          (container.nativeCSS.dirtySheets ??= new Set()).add(instance)
      }
      const listen = instance.reactListen
      instance.syncCSS(transaction(container))
      // a fieldset's disabled reaches the native controls inside it
      if (instance.dom.tag === 'fieldset' && !prior.disabled !== !props.disabled)
        markDescendantControls(instance)
      if (keepsNativeProps(instance, prior, props, listen)) {
        invalidatePreparedTree(instance)
        markDOMControl(instance)
        return
      }
      applyProps(
        container,
        transaction(container),
        instance,
        instance.props,
        nativeDOMProps(instance, instance.dom),
      )
    } else if (instance.props.svgShape?.tag) {
      const reference = instance.props.svgShape.styleReference
      const prior = instance.svgFacts
      if (container.nativeCSS && reference) {
        const txn = transaction(container)
        const motion = svgMotion(next)
        if (motion !== svgMotion(prior)) {
          instance.props = {
            ...instance.props,
            styleBindings: motionBindings(motion, true),
          }
          detachChangedValueBindings(instance, instance.props)
          container.pending.add(instance)
        }
        txn.setCssElement(instance.node, type, next, prior, false, reference)
        instance.svgFacts = next
      }
      if (!sameSvgSource(next, prior, svgSourceKeys)) {
        const shape = domSvgShape(type, next)
        shape.styleReference = reference
        instance.props = { ...instance.props, svgShape: shape }
        markVector(instance)
      }
    } else if (coreProps(next)) {
      if (instance.props.svgShape) {
        instance.props = next
        markVector(instance)
      } else if (sameNativeHostProps(instance.kind, instance.props, next)) {
        instance.props = next
        markDOMControl(instance)
      } else applyProps(container, transaction(container), instance, instance.props, next)
    }
  },
  hideInstance(instance: PeachInstance) {
    instance.offscreen = true
    if (instance.props.svgShape) return markVector(instance)
    instance.valueBindings?.get(DISPLAY.field)?.detach()
    instance.valueBindings?.delete(DISPLAY.field)
    if (instance.dom) instance.container.pending.add(instance)
    // react hides a new subtree before placing it; materialize applies the hidden display then
    applyVisibility(instance, true)
  },
  unhideInstance(instance: PeachInstance) {
    invalidatePreparedTree(instance)
    preparedBranchOwners.delete(instance)
    instance.offscreen = false
    if (instance.props.svgShape) return markVector(instance)
    instance.container.pending.add(instance)
    applyVisibility(instance, false)
  },
}

const applyVisibility = (instance: PeachInstance, hidden: boolean) => {
  if (instance.node === NODE_NONE) return
  const tx = transaction(instance.container)
  if (retainActivityBackings) tx.setActivityVisibility(instance.node, hidden)
  if (instance.rnStyleFacts !== undefined)
    syncRnStyle(instance.container, tx, instance, instance.props)
  else tx.setStyle(instance.node, styleRecord([display(instance, hidden)]))
}

declare function require(id: 'react-reconciler'): typeof Reconciler

const createStockReconciler = () => {
  if (process.env.ONE_REACT_RUNTIME === 'one')
    throw new Error('stock reconciler disabled for this build')
  const noop = () => {}
  const nil = () => null
  const yes = () => true
  const no = () => false
  const instance = require('react-reconciler')({
    ...reactHost,
    rendererPackageName: 'peach-core',
    rendererVersion: version,
    extraDevToolsConfig: null,
    supportsMutation: true,
    supportsPersistence: false,
    supportsHydration: false,
    isPrimaryRenderer: false,
    noTimeout: -1,
    scheduleTimeout: (fn, delay) => setTimeout(fn, delay),
    cancelTimeout: (id) => clearTimeout(id),
    supportsMicrotasks: true,
    scheduleMicrotask: queueMicrotask,
    bindToConsole: (method, args) =>
      Function.prototype.bind.call(Reflect.get(console, method), console, ...args),
    preparePortalMount: noop,
    getInstanceFromNode: nil,
    beforeActiveInstanceBlur: noop,
    afterActiveInstanceBlur: noop,
    prepareScopeUpdate: noop,
    getInstanceFromScope: nil,
    detachDeletedInstance: noop,
    clearContainer(container) {
      for (const child of [...container.root.mounted])
        remove(container, container.root, child)
    },
    setCurrentUpdatePriority: (next) => void (priority = next),
    getCurrentUpdatePriority: () => priority,
    resolveUpdatePriority: () =>
      hasReactDOMPriority() ? DiscreteEventPriority : priority || DefaultEventPriority,
    NotPendingTransition: null,
    HostTransitionContext: transitionContext,
    resetFormInstance: noop,
    requestPostPaintCallback: noop,
    shouldAttemptEagerTransition: no,
    trackSchedulerEvent: noop,
    resolveEventType: nil,
    resolveEventTimeStamp: () => -1.1,
    maySuspendCommit: no,
    maySuspendCommitOnUpdate: no,
    maySuspendCommitInSyncRender: no,
    preloadInstance: yes,
    startSuspendingCommit: nil,
    suspendInstance: noop,
    suspendOnActiveViewTransition: noop,
    waitForCommitToBeReady: nil,
    getSuspendedCommitReason: nil,
  } satisfies PeachHostConfig)
  instance.injectIntoDevTools()
  return instance
}
let stockReconciler: ReturnType<typeof createStockReconciler> | undefined
const getStockReconciler = () => (stockReconciler ??= createStockReconciler())
const oneContainers = new WeakSet<object>()
let oneRenderer: ReturnType<typeof createOneRenderer> | undefined

function interactionActive(container: Container) {
  return !!(
    container.handlingInteraction ||
    container.scrolling?.size ||
    container.gesturing?.size ||
    container.core.scrollReportInteraction?.()
  )
}

function trackInteraction(container: Container, event: PeachEvent) {
  if (event.type === EventType.scroll) {
    const { phase, node } = event
    if (phase === ScrollPhase.dragBegan || phase === ScrollPhase.momentumBegan)
      (container.scrolling ??= new Set()).add(node)
    else if (phase === ScrollPhase.dragEnded || phase === ScrollPhase.momentumEnded)
      container.scrolling?.delete(node)
  } else if (event.type === EventType.gesture && event.recognizer !== container.hover) {
    const key =
      event.recognizer > DOM_LONG_PRESS
        ? event.recognizer
        : `${event.node}:${event.recognizer}`
    if (event.state === GestureState.began || event.state === GestureState.active)
      (container.gesturing ??= new Set()).add(key)
    else if (event.state !== GestureState.possible) container.gesturing?.delete(key)
  } else if (event.type === EventType.appState) {
    container.scrolling?.clear()
    container.gesturing?.clear()
  }
}

// a portal renders into a root or, as in a browser, into any element
type PortalParent = Container | PeachInstance
const containerOf = (parent: PortalParent) =>
  parent instanceof PeachInstance ? parent.container : parent

function createOneRenderer() {
  installRuntimeScheduler()
  type LiveSample = { props: ReactHostProps; sources: Set<Value<unknown>> }
  type LiveProps = {
    type: string
    authored: ReactHostProps
    sampled: ReactHostProps
    sources: Map<Value<unknown>, () => void>
    scheduled: boolean
  }
  const live = new WeakMap<PeachInstance, LiveProps>()
  let hasLiveProps = false

  const isRecord = (value: unknown): value is Record<string, unknown> =>
    typeof value === 'object' && value !== null && !Array.isArray(value)

  function sampleProps(props: ReactHostProps): LiveSample | undefined {
    let sampled: Record<string, unknown> | undefined
    let sources: Set<Value<unknown>> | undefined
    for (const name in props) {
      if (name === 'children') continue
      const value = props[name]
      if (typeof value !== 'object' || value === null) continue
      if (isValue(value)) {
        ;(sources ??= new Set()).add(value)
        ;(sampled ??= { ...props })[name] = value.get()
      } else if (name === 'style' && isRecord(value)) {
        let style: Record<string, unknown> | undefined
        for (const field in value) {
          const property = value[field]
          if (typeof property !== 'object' || property === null || !isValue(property))
            continue
          ;(sources ??= new Set()).add(property)
          ;(style ??= { ...value })[field] = property.get()
        }
        if (style) (sampled ??= { ...props }).style = style
      }
    }
    if (sampled && sources) return { props: sampled, sources }
  }

  function bindProps(
    instance: PeachInstance,
    type: string,
    props: ReactHostProps,
    sample: LiveSample | undefined,
  ) {
    let binding = hasLiveProps ? live.get(instance) : undefined
    if (!binding) {
      if (!sample) return
      binding = {
        type,
        authored: props,
        sampled: sample.props,
        sources: new Map(),
        scheduled: false,
      }
      hasLiveProps = true
      live.set(instance, binding)
    }
    binding.authored = props
    binding.sampled = sample?.props ?? props
    for (const [source, stop] of binding.sources) {
      if (sample?.sources.has(source)) continue
      stop()
      binding.sources.delete(source)
    }
    if (!sample) {
      live.delete(instance)
      return
    }
    const current = binding
    for (const source of sample.sources) {
      if (current.sources.has(source)) continue
      current.sources.set(
        source,
        source.subscribe(() => {
          if (current.scheduled) return
          current.scheduled = true
          queueMicrotask(() => {
            current.scheduled = false
            if (live.get(instance) !== current || !current.sources.size) return
            const next = sampleProps(current.authored)?.props ?? current.authored
            const previous = current.sampled
            current.sampled = next
            commitHostMutation(instance, () =>
              reactHost.commitUpdate(instance, current.type, previous, next),
            )
          })
        }),
      )
    }
  }

  const scheduler = runtimeScheduler(globalThis.nativeRuntimeScheduler)
  return createRenderer<PeachInstance, PortalParent, object>(
    {
      getRootHostContext: reactHost.getRootHostContext,
      getChildHostContext: reactHost.getChildHostContext,
      createTextInstance: (text, container, context) =>
        reactHost.createTextInstance(text, containerOf(container), context),
      shouldSetTextContent: reactHost.shouldSetTextContent,
      resetTextContent: reactHost.resetTextContent,
      getPublicInstance: reactHost.getPublicInstance,
      commitTextUpdate: reactHost.commitTextUpdate,
      appendInitialChild: reactHost.appendInitialChild,
      appendChild: reactHost.appendChild,
      insertBefore: reactHost.insertBefore,
      removeChild: reactHost.removeChild,
      removeChildren: reactHost.removeChildren,
      appendChildToContainer(parent, child) {
        if (parent instanceof PeachInstance) reactHost.appendChild(parent, child)
        else reactHost.appendChildToContainer(parent, child)
      },
      insertInContainerBefore(parent, child, before) {
        if (parent instanceof PeachInstance) reactHost.insertBefore(parent, child, before)
        else reactHost.insertInContainerBefore(parent, child, before)
      },
      removeChildFromContainer(parent, child) {
        if (!(parent instanceof PeachInstance))
          reactHost.removeChildFromContainer(parent, child)
        // an element removed in the same commit released its portal's children with it
        else if (child.node === NODE_NONE)
          parent.mounted.splice(parent.mounted.indexOf(child), 1)
        else reactHost.removeChild(parent, child)
      },
      // an element's root commits once, however many portals render into it
      prepareForCommit(parent) {
        const container = containerOf(parent)
        if (!container.committing) reactHost.prepareForCommit(container)
      },
      resetAfterCommit(parent) {
        const container = containerOf(parent)
        if (container.committing) reactHost.resetAfterCommit(container)
      },
      hideInstance: reactHost.hideInstance,
      unhideInstance: reactHost.unhideInstance,
      isContainer: (value): value is PortalParent =>
        value instanceof PeachInstance ||
        (typeof value === 'object' && value !== null && oneContainers.has(value)),
      isBindableText: (value) => isValue(value) && typeof value.get() === 'string',
      prepareInitialInstance:
        process.env.ONE_PLATFORM === 'ios' || process.env.ONE_PLATFORM === 'macos'
          ? (type, props, container, context) => {
              if (type === 'form') return null
              for (const name in props) {
                if (name === 'children') continue
                const value = props[name]
                if (typeof value !== 'object' || value === null) continue
                if (isValue(value)) return null
                if (name === 'style' && isRecord(value)) {
                  for (const field in value) {
                    const property = value[field]
                    if (
                      typeof property === 'object' &&
                      property !== null &&
                      isValue(property)
                    )
                      return null
                  }
                }
              }
              return reactHost.createInstance(
                type,
                props,
                containerOf(container),
                context,
              )
            }
          : undefined,
      prepareDetachedTree:
        process.env.ONE_PLATFORM === 'ios'
          ? (root, _parent, kind) =>
              kind === 'speculative-list-row'
                ? undefined
                : prepareDetachedTree(root, scheduler, kind === 'hidden')
          : undefined,
      createInstance(type, props, container, context) {
        const sampled = hasLiveValues() ? sampleProps(props) : undefined
        const instance = reactHost.createInstance(
          type,
          sampled?.props ?? props,
          containerOf(container),
          context,
        )
        if (sampled) bindProps(instance, type, props, sampled)
        return instance
      },
      commitUpdate(instance, type, previous, props) {
        const sampled = hasLiveValues() ? sampleProps(props) : undefined
        reactHost.commitUpdate(
          instance,
          type,
          (hasLiveProps ? live.get(instance)?.sampled : undefined) ?? previous,
          sampled?.props ?? props,
        )
        if (sampled || hasLiveProps) bindProps(instance, type, props, sampled)
      },
      disposeInstance(instance) {
        if (!hasLiveProps) return
        const binding = live.get(instance)
        if (!binding) return
        live.delete(instance)
        for (const stop of binding.sources.values()) stop()
      },
      commitBindableText(instance, value) {
        if (!isValue(value)) throw new Error('Invalid native text binding')
        const { container, props } = instance
        const next = { ...props, children: value }
        if (instance.node === NODE_NONE) instance.props = next
        else applyProps(container, transaction(container), instance, props, next)
      },
      commitMount(instance, type, props) {
        if (reactHost.finalizeInitialChildren(instance, type, props))
          reactHost.commitMount(instance)
      },
      hideTextInstance: reactHost.hideInstance,
      unhideTextInstance: reactHost.unhideInstance,
    },
    {
      scheduler,
      hasReactDOMPriority: () => hasReactDOMPriority(),
      hasEventPriority: () =>
        priority !== NoEventPriority && priority !== DefaultEventPriority,
      concurrentStoreUpdates:
        Reflect.get(globalThis, '__oneConcurrentStoreUpdates') === true,
      refreshFamily:
        process.env.NODE_ENV === 'development'
          ? globalThis.__oneNative?.refreshFamily
          : undefined,
      diagnostics: {
        active: diagnosticsActive,
        interactionActive,
        highlightsEnabled:
          process.env.NODE_ENV === 'development' ? renderHighlightsEnabled : () => false,
        highlightNodeId: (instance) =>
          instance.node !== NODE_NONE &&
          instance.container.nodes.get(instance.node) === instance
            ? instance.node
            : undefined,
        commit(root, renders, highlights) {
          const container = containerOf(root)
          const interacting = interactionActive(container)
          if (process.env.NODE_ENV === 'development')
            recordDevRenders(renders, interacting)
          const timing = container.oneProfilerCommit
          container.oneProfilerCommit = undefined
          if (timing) {
            const commit = { ...timing, interactionAtCommit: interacting }
            recordProfilerCommit(
              globalThis.__oneProfilerActive === true
                ? { ...commit, renders }
                : { ...commit, components: summarizeComponentRenders(renders, false) },
            )
          }
          if (
            process.env.NODE_ENV === 'development' &&
            highlights.length &&
            typeof __peachCall === 'function'
          )
            __peachCall('renderHighlights', JSON.stringify(highlights))
        },
      },
      onCaughtError: reportCaughtRenderError,
      onUncaughtError: reportUncaughtRenderError,
    },
  )
}

export { notifyReactRenderError, onReactRenderError }

const reportCaughtRenderError = (error: unknown) => reportReactRenderError(error, true)
const reportUncaughtRenderError = (error: unknown) => reportReactRenderError(error, false)

export function findHostInstance(component: unknown): PeachInstance | null {
  const instance = oneRenderer?.findHostInstance(component)
  if (instance !== undefined) return instance
  const host: unknown = stockReconciler?.findHostInstance(component)
  return host instanceof PeachInstance ? host : null
}

function makeContainer(
  core: PeachCore & PeachHtmlGeometry,
  surface: PeachSurface,
  node: PeachNode,
): Container {
  return {
    core,
    nativeCSS: core.extension('css-cascade-v1')
      ? { sheets: new Map(), nextSheet: 0, nextVectorStyle: 0 }
      : undefined,
    commits: 0,
    committing: false,
    unmounting: false,
    retained: new Map(),
    surface,
    txn: null,
    root: { node, mounted: [] },
    blockRoot: false,
    documentRoot: false,
    nodes: new Map(),
    ids: new Map(),
    resources: new Map(),
    pending: new Set(),
    domControls: new Set(),
    presenters: new Set(),
    unnamedRoutes: [],
    dirtyVectors: new Set(),
    dirtyContainerHosts: new Set(),
    presentationAnchors: new Map(),
    coreCommitting: false,
    seen: false,
    focusChanges: [],
    focusListeners: new Set(),
  }
}

export function createRoot(
  core: PeachCore & PeachHtmlGeometry,
  surface: PeachSurface,
  afterDefaultUpdateFrame: (callback: () => void) => void = renderWithFrame,
): PeachRoot {
  const txn = new Commit(core, surface)
  const created = txn.create(NodeKind.box)
  txn.setStyle(created, styleRecord(ROOT_STYLE))
  txn.setRoot(created)
  txn.commit()
  const node = txn.node(created)
  const container = makeContainer(core, surface, node)
  attachFocusClient(container)
  attachNativeStylesheetSync(container)
  if (process.env.ONE_REACT_RUNTIME === 'one') {
    const renderer = (oneRenderer ??= createOneRenderer())
    oneContainers.add(container)
    const root = renderer.createRoot(container, null, afterDefaultUpdateFrame)
    const unsubscribe =
      process.env.NODE_ENV === 'development'
        ? globalThis.__oneNative?.onRefresh((update) =>
            renderer.flushSync(() => root.refresh(update)),
          )
        : undefined
    return rootHandle(
      container,
      (children) => renderer.flushSync(() => root.render(children)),
      unsubscribe,
      renderer.shareUrgentWork,
    )
  } else {
    const root = getStockReconciler().createContainer(
      container,
      ConcurrentRoot,
      null,
      false,
      null,
      '',
      reportUncaughtRenderError,
      reportCaughtRenderError,
      (error) => console.error(error),
      () => {},
      null,
    )
    container.fiberRoot = asFiberRoot(root)
    if (container.fiberRoot) inspectableRoots.add(container.fiberRoot)
    return rootHandle(container, (children) => renderStockRoot(root, children))
  }
}

function renderStockRoot(root: Reconciler.OpaqueRoot, children: ReactNode) {
  const stock = getStockReconciler()
  stock.updateContainerSync(children, root, null, null)
  stock.flushSyncWork()
}

function attachNativeStylesheetSync(container: Container) {
  const native = container.nativeCSS
  if (!native) return
  native.releaseStylesheets = subscribeNativeStylesheets(() => {
    if (
      container.committing ||
      container.coreCommitting ||
      container.unmounting ||
      !native.registeredSheets ||
      native.registeredSheets === getNativeStylesheets()
    )
      return
    flushCoreCommit(container)
  })
}

function renderedText(instance: PeachInstance) {
  if (instance.kind !== NodeKind.text) return
  const { children } = instance.props
  return isValue(children) ? String(children.get()) : textOf(children)
}

const renderedHtml = (container: Container) =>
  container.root.mounted.find((node) => node.dom?.tag === 'html')

// a rendered <html> starts its own selector tree, apart from the root's stand-in body
const selectorRoot = (container: Container) =>
  renderedHtml(container)?.node ?? container.root.node

function rootHandle(
  container: Container,
  update: (children: ReactNode) => void,
  unsubscribeRefresh?: () => void,
  shareUrgentWork?: PeachRoot['shareUrgentWork'],
): PeachRoot {
  let htmlNode: PeachNode | undefined
  let htmlFacts: ElementFacts | undefined
  const documentNode = () =>
    (htmlNode ??= container.core.querySelector(
      container.root.node,
      SelectorQuery.closest,
      'html',
      compileDOMSelector,
    )[0])
  const viewportElement = (tag: 'html' | 'body') =>
    new (class extends ElementAttributes {
      readonly dom = { tag, props: {} }
      get id() {
        return this.getAttribute('id') ?? ''
      }
      set id(value: string) {
        this.setAttribute('id', value)
      }
      readonly tagName = tag.toUpperCase()
      readonly container = container
      get node() {
        return container.root.node
      }
      override styleNode(property: string) {
        return tag === 'html' && inheritsFromHtml(property)
          ? (documentNode() ?? this.node)
          : this.node
      }
      get clientWidth() {
        return tag === 'html'
          ? (container.core.styleViewport?.().width ?? super.clientWidth)
          : super.clientWidth
      }
      get clientHeight() {
        return tag === 'html'
          ? (container.core.styleViewport?.().height ?? super.clientHeight)
          : super.clientHeight
      }
      protected attributesWritten(name: string) {
        const css = container.nativeCSS
        if (!css) return
        const dir = html.dir === 'auto' ? '' : (html.dir ?? '')
        if (tag === 'html' && name === 'dir') container.core.documentDirection?.(dir)
        const root = elementFacts(html, html.dom.props)
        const page = elementFacts(body, body.dom.props)
        const inherited = new Map(root.inlineStyle)
        const box = new Map<string, { value: string; important: boolean }>()
        if (dir) box.set('direction', { value: dir, important: false })
        for (const [key, declaration] of inherited) {
          if (inheritsFromHtml(key)) continue
          inherited.delete(key)
          box.set(key, {
            ...declaration,
            value: declaration.value.replace(HTML_LENGTH, (whole, count, unit) =>
              unit ? `${count}r${unit}` : whole,
            ),
          })
        }
        if (tag === 'html') {
          const write = () => {
            const node = documentNode()
            if (!node) return
            const next = { ...root, inlineStyle: inherited }
            transaction(container).setCssElement(node, 'html', next, htmlFacts)
            htmlFacts = next
          }
          // the first css commit creates the html element above body
          if (documentNode()) write()
          else css.adoptHtml = write
        }
        css.documentBody = {
          ...page,
          inlineStyle: new Map([...box, ...(page.inlineStyle ?? [])]),
        }
        syncRootCSS(container, container.blockRoot)
        if (!container.committing) flushCoreCommit(container)
      }
    })()
  const html = viewportElement('html')
  const body = viewportElement('body')
  let selectionChangePending = false
  const selection = new PeachSelection(
    container.core,
    container.surface,
    (node) => container.nodes.get(node),
    () => {
      if (selectionChangePending) return
      selectionChangePending = true
      queueMicrotask(() => {
        selectionChangePending = false
        const event = new WebEvent('selectionchange')
        event.isTrusted = true
        dispatchOuter(event, domDocument)
      })
    },
  )
  const select = (selector: string) => {
    const found = container.core
      .querySelector(
        selectorRoot(container),
        SelectorQuery.all,
        String(selector),
        compileDOMSelector,
      )
      .flatMap((handle) => {
        const match = container.nodes.get(handle)
        return match ? [match] : []
      })
    const rendered = renderedHtml(container)
    return rendered?.matches(selector) ? [rendered, ...found] : found
  }
  const { document, skip } = createPeachDocument(
    (stage, onFinish, types) =>
      container.core.cssViewTransition?.(container.surface, stage, onFinish, types) ?? 0,
    (update) => {
      let result: unknown
      flushDOMUpdates(() => {
        result = update()
      })
      return result
    },
    flushSyncWork,
    selection,
    domDocument,
    () => ownWindow.get(),
    select,
  )
  const ownWindow = rootWindow(
    container.core,
    document,
    () => renderedHtml(container) ?? html,
  )
  container.document = document
  const releaseDocument = documentRoot({
    document,
    selection: () => selection,
    hit: (x, y) => hitElement(container, x, y),
    elementById: (id) => {
      let first: PeachInstance | undefined
      for (const match of container.ids.get(id) ?? []) {
        if (!first || first.compareDocumentPosition(match) & DOCUMENT_POSITION.preceding)
          first = match
      }
      return first
    },
    focused: () => focusedInstance(container),
    element: () => renderedHtml(container) ?? html,
    body: () =>
      renderedHtml(container)?.mounted.find((node) => node.dom?.tag === 'body') ?? body,
    select,
  })
  // window and document listeners hear the keys the core routes to the root
  // when nothing is focused; keep the flag in root's CSS host state so
  // deriveDomElement preserves it across setDomListen and body adoption
  const syncRootKeys = () => {
    const listening = outerListensFor(KEY_TYPES)
    if (listening === !!container.rootKeys || !container.core.focus) return
    container.rootKeys = listening
    const flags = listening ? FocusFlag.keys : 0
    const txn = transaction(container)
    if (container.nativeCSS?.body)
      txn.appendCss(container.root.node, txn.payload.state(flags))
    else txn.setFocus(container.root.node, flags, 0)
    if (!container.committing) flushCoreCommit(container)
  }
  syncRootKeys()
  let outerListen: DomListen | undefined
  const syncOuterRoute = () => {
    if (!container.core.domRoute) return
    const masks = outerListenerMasks(DOM_ROUTE_INDEX)
    const listen = { reactCapture: 0, reactBubble: 0, ...masks }
    if (outerListen && sameDomListen(outerListen, listen)) return
    outerListen = listen
    const txn = transaction(container)
    txn.setDomListen(container.root.node, NODE_NONE, DomListenFlag.outer, listen)
    txn.observe(
      container.root.node,
      (listen.capture | listen.bubble) & (POINTER_BITS | MOUSE_BITS) ? Observe.touch : 0,
    )
    if (!container.committing) flushCoreCommit(container)
  }
  syncOuterRoute()
  const releaseKeys = watchOuterListeners(() => {
    syncRootKeys()
    syncOuterRoute()
  })
  const snapshotNode = (instance: PeachInstance): PeachTreeNode => ({
    node: instance.node,
    observe: observed(instance.props, instance.parent, instance),
    children: instance.props.svgRoot ? [] : instance.mounted.map(snapshotNode),
  })
  const accessibleNodes = (
    instance: PeachInstance,
    out: PeachAccessibleNode[],
    individualLayers: boolean,
    resolveDetails: boolean,
    parent?: PeachNode,
  ) => {
    const accessibility = instance.dom
      ? container.core.accessibilityRecord?.(instance.node)
      : instance.props.accessibility
    if (
      instance.offscreen ||
      (instance.presentation && !instance.presentation.open) ||
      (accessibility?.flags ?? 0) & AccessibilityFlag.hidden
    )
      return
    const text = renderedText(instance)
    const accessible = !!(accessibility || text)
    if (accessible)
      out.push({
        node: instance.node,
        parent,
        accessibility,
        details:
          resolveDetails && accessibility
            ? container.core.accessibilityDetails?.(instance.node, accessibility)
            : undefined,
        text,
        interactive: !!(instance.props.onGesture || instance.props.onTouch),
      })
    for (const child of instance.mounted)
      if (!individualLayers || !child.presentation)
        accessibleNodes(
          child,
          out,
          individualLayers,
          resolveDetails,
          accessible ? instance.node : parent,
        )
  }
  const handle = <E extends PeachEvent>(event: E, handler?: (event: E) => void) => {
    if (!handler) return
    const input =
      event.type === EventType.accessibilityActionInvoked ||
      (event.type === EventType.touch &&
        (event.phase === TouchPhase.began || event.phase === TouchPhase.ended)) ||
      (event.type === EventType.gesture && event.state === GestureState.ended)
    const handling = container.handlingInteraction
    const continuous =
      event.type === EventType.wheel ||
      (event.type === EventType.scroll && event.phase === ScrollPhase.moved)
    if (continuous && oneRenderer && diagnosticsActive())
      container.handlingInteraction = true
    try {
      if (input) runWithDiscreteEventPriority(() => handler(event))
      else handler(event)
    } finally {
      container.handlingInteraction = handling
    }
  }
  return {
    document,
    shareUrgentWork,
    get activeElement() {
      return focusedInstance(container) ?? null
    },
    getNode: (node) => container.nodes.get(node),
    subscribeFocus(listener) {
      container.focusListeners.add(listener)
      return () => void container.focusListeners.delete(listener)
    },
    get commits() {
      return container.commits
    },
    hasContent: () => container.root.mounted.some((child) => child.dom?.tag !== 'style'),
    snapshot() {
      return { children: container.root.mounted.map(snapshotNode) }
    },
    accessibility(resolveDetails = true) {
      const out: PeachAccessibleNode[] = []
      const layers = [...container.presentationAnchors.values()]
      const modal = layers.findLastIndex(
        ({ presentation }) => presentation?.open && presentation.modal,
      )
      const roots = modal < 0 ? container.root.mounted : layers.slice(modal)
      for (const child of roots) accessibleNodes(child, out, modal >= 0, resolveDetails)
      return out
    },
    render(element) {
      update(createElement(CoreContext, { value: container.core }, element))
    },
    dispatch(events, work, stage) {
      const track = events.length && oneRenderer && diagnosticsActive()
      let controlsRestyled = false
      for (const event of events) {
        if (track || container.scrolling?.size || container.gesturing?.size)
          trackInteraction(container, event)
        if (event.type === EventType.appState) documentAppState(event.state)
        else if (event.type === EventType.intersection) intersectionChanged(event)
        else if (event.type === EventType.textSelect && !event.node) selection.sync()
        else if (event.type === EventType.gesture && event.recognizer === container.hover)
          handle(event, (hover) => dispatchDOMHover(container, hover))
        else if (event.type === EventType.wheel)
          handle(event, (wheel) => dispatchDOMWheel(container, wheel))
        else if (
          event.type === EventType.touch &&
          (event.focusPress || event.node === container.root.node)
        )
          handle(event, (touch) => {
            const instance = container.nodes.get(touch.node)
            let prevented = false
            try {
              if (!touch.node)
                prevented = domPointers(container).tapPrevented(touch.pointer)
              else if (instance?.dom || touch.node === container.root.node)
                prevented = domPointers(container).touch(touch) ?? false
              else instance?.props.onTouch?.(touch)
            } finally {
              if (touch.focusPress)
                container.core.focus?.(
                  touch.surface,
                  touch.focusPress,
                  prevented ? FocusOrigin.pressCancel : FocusOrigin.pressDefault,
                )
            }
          })
        else {
          const instance = container.nodes.get(event.node)
          if (!instance) continue
          const { props } = instance
          if (event.type === EventType.textSelect)
            handle(event, () =>
              dispatchDOMEvent(domEvent('select', instance, event.timeMs, false), null),
            )
          else if (event.type === EventType.contextMenu)
            handle(event, (menu) =>
              domPointers(container).emitContextMenu(
                instance,
                menu.surfaceX,
                menu.surfaceY,
                menu.timeMs,
                true,
              ),
            )
          else if (event.type === EventType.animationFinish)
            finishAnimation(instance, event.id)
          else if (event.type === EventType.cssMotion)
            handle(event, (motion) => dispatchDOMMotion(instance, motion))
          else if (event.type === EventType.gesture)
            handle(
              event,
              event.recognizer === DOM_TAP
                ? (tap) => dispatchDOMTap(instance, tap)
                : event.recognizer === DOM_LONG_PRESS
                  ? (press) => dispatchDOMLongPress(instance, press)
                  : props.onGesture,
            )
          else if (event.type === EventType.touch) handle(event, props.onTouch)
          else if (event.type === resizeEventType) markResizeTarget(instance)
          else if (event.type === EventType.controlStyle) {
            if (!instance.nativeControl) continue
            container.domControls.add(instance)
            controlsRestyled = true
          } else if (event.type === EventType.frameChanged) {
            if (!container.core.resizeBox) markResizeTarget(instance)
            handle(event, props.onFrame)
            const parent = instance.parent
            if (parent instanceof PeachInstance) handle(event, parent.props.onChildFrame)
          } else if (event.type === EventType.scroll) {
            handle(event, props.onScroll)
            // a dom element's handler already fires its listeners
            if (!instance.dom && listensFor(instance, SCROLL_TYPES))
              handle(event, (scroll) =>
                domScrollPhase(instance, scroll, (type, userInitiated) =>
                  dispatchDOMScroll(instance, type, userInitiated),
                ),
              )
          } else if (event.type === EventType.listRange) handle(event, props.onListRange)
          else if (event.type === EventType.listProjection) {
            handle(event, props.onListProjection)
            const parent = instance.parent
            if (parent instanceof PeachInstance && parent.props.onChildListProjection)
              handle(event, (projection) =>
                parent.props.onChildListProjection?.(projection, instance),
              )
          } else if (event.type === EventType.accessibilityActionInvoked)
            // the core offers an element's activation when it takes taps, and a slider's steps
            handle(
              event,
              instance.dom
                ? (invoked) => {
                    if (invoked.action === AccessibilityAction.activate)
                      dispatchDOMClick(instance, invoked)
                    else if (invoked.action === AccessibilityAction.increment)
                      dispatchDOMStep(instance, true)
                    else if (invoked.action === AccessibilityAction.decrement)
                      dispatchDOMStep(instance, false)
                  }
                : props.onAccessibilityAction,
            )
          else if (event.type === EventType.resourceLoaded) handle(event, props.onLoad)
          else if (event.type === EventType.resourceFailed) handle(event, props.onError)
        }
      }
      if (controlsRestyled) flushCoreCommit(container)
      if (stage === 'events') return
      const delivered = events.length || stage === 'finish'
      const resized =
        (work?.[0] !== false || !container.core.resizeBox) &&
        deliverResizeObservations(container.core)
      if (delivered && work?.[1] !== false) deliverIntersections()
      if (delivered || resized) {
        flushValues()
        flushSyncWork()
      }
    },
    unmount() {
      container.nativeCSS?.releaseStylesheets?.()
      unsubscribeRefresh?.()
      releaseDocument()
      ownWindow.release()
      releaseKeys()
      skip()
      document.getSelection().removeAllRanges()
      container.unmounting = true
      if (container.fiberRoot) inspectableRoots.delete(container.fiberRoot)
      for (const removeNow of container.retained.values()) removeNow()
      update(null)
      if (container.detachedRetirements) {
        for (const retire of container.detachedRetirements) retire(Infinity)
        container.detachedRetirements.length = 0
      }
    },
  }
}
