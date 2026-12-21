import {
  installSkinFrameCapture,
  installSkinShaderPrewarm,
  skinRippleDuration,
  skinRippleProgram,
} from '../../../../one-v3/src/skin/frameSwap'
import {
  containerSpecPayload,
  observeNativeContainer,
  queueNativeContainer,
  releaseNativeContainer,
  sameContainerSpec,
  sendNativeContainer,
} from '../../ios/container-events'
import { dispatchKeyboardEvent } from '../../ios/keyboard-events'
import { dispatchNativeNodeEvents, nodeEvents } from '../../native/event-handlers'
import {
  observeStyleViewport,
  styleViewport,
  type DeviceMetrics,
} from '../../native/style-viewport'
import { attachNativeValues } from '../../value/native'
import {
  PeachError,
  PeachStatus,
  resourceInfo,
  type PeachCore,
  type PeachHtmlGeometry,
  type PeachDevice,
  type PeachEvent,
  type PeachNode,
  type PeachSurface,
  type AnimationState,
  type PeachRect,
  type PeachResizeBox,
  type PeachTxn,
  type NestedScrollEvent,
  type NestedScrollResult,
  type NestedScrollHandler,
  type PeachFocusClient,
  type PeachHostKey,
  type ScrollReportHandler,
  type VideoSnapshot,
} from '../../web/coreContract'
import {
  clearAndroidInput,
  configureAndroidInput,
  configureAndroidSelect,
  supportsAndroidInput,
} from '../android/dom-input'
import { configureAndroidPresentation } from '../android/dom-presentation'
import { clearDesktopInput, configureDesktopInput } from '../native/desktop-input'
import { androidIFrameContainer, iframeContainer } from '../native/iframe-container'
import { packedListRecord, type PeachListPlan } from '../native/list-record'
import { EVENT_BYTES, EVENT_CAP, readEvents } from '../web/event-record'
import { handleOf } from '../web/handle'
import {
  motionRecord,
  paragraphRecord,
  pointerRecord,
  recognizerRecord,
  scrollRecord,
} from '../web/input-record'
import { nestedEvent, nestedRequest } from '../web/nested-scroll'
import { opCode } from '../web/op-code'
import { polylineRecord } from '../web/polyline-record'
import {
  clearControl,
  configureDisclosure,
  configureInput,
  configureProgress,
  configureSelect,
} from './dom-controls'
import {
  clearDesktopPresentation,
  configureDesktopPresentation,
  configurePresentation,
} from './dom-presentation'
import type {
  KeyboardEvent,
  KeyboardEventName,
} from '../../../../one-v3/src/platform/keyboardEventTypes'
import type { SwiftUIControlLayout } from '../../globals/swift-ui-fields'
import type { MarkdownTaskEvent, MarkdownUpdate } from '../../markdown/contract'
import type { NativeMeasurement, SafeAreaValues } from '../../native/hostCallContract'
import type { PlatformConstants } from '../../native/hostCallContract'
import type { AppleAppState } from '../../one/apple-lifecycle.ios'
import type { AnyHybridObject } from 'react-native-nitro-modules'

type EncodedEvent<E extends PeachEvent> = E extends { type: 5 }
  ? Omit<E, 'node' | 'recognizer'> & { node: string; recognizer: string }
  : Omit<E, 'node'> & { node: string }
type NativeEvent = EncodedEvent<PeachEvent>
type NativeNestedEvent = Omit<NestedScrollEvent, 'target' | 'parent' | 'child'> & {
  target: string
  parent: string
  child: string
}

type HandlePair = readonly [low: number, high: number]
type Handle = number | string | HandlePair
// the host calls one function for each of the focus client's callbacks; Linux sends string handles
type FocusCall =
  | [kind: 'focus', previous: Handle, next: Handle, visible: boolean]
  | [kind: 'key', target: Handle, key: PeachHostKey]
  | [kind: 'text', target: Handle, before: boolean, kindCode: number, data: string | null]
  | [kind: 'activate' | 'close', target: Handle]

type Results = {
  appleAppState: AppleAppState
  videoState: VideoSnapshot | null
  assetURL: string
  assetScale: number
  fontWeightAxis: number
  fontOpticalSizeAxis: number
  // the keyboard frame as x, y, width and height, all zero while hidden
  virtualKeyboardOverlaysContent: readonly number[]
  fontTracking: number
  hasHybridView: boolean
  swiftUIControl: SwiftUIControlLayout | null
  swiftUIAsyncAction: void
  markdown: number | undefined
  markdownTask: MarkdownTaskEvent
  safeAreaValues: SafeAreaValues
  decodeUtf8: string
  abiVersion: number
  normalizeBarColor: number | null
  deviceMetrics: DeviceMetrics
  bundleURL: string
  routeRequests: string
  portalFrames: string
  platformConstants: PlatformConstants
  extension: number
  styleSchema: number
  createSurface: number
  create: Handle
  localStorage: number | string | null | undefined
  cssMaskSupports: boolean
  querySelector: Handle[]
  cssAnimate: number
  cssAnimation: AnimationState
  animationTimes: number[]
  nodeBoundingClientRect: PeachRect
  nodeFrame: PeachRect
  nodeVector: Uint8Array
  computedStyle: Uint8Array
  nodeContentSize: { width: number; height: number } | undefined
  nodeGeometry: number[] | null
  resizeBox: PeachResizeBox
  nodeClientRects: number[]
  resourceRead: [number, number, number] | null
  mediaMatch: boolean | null
  scrollIntoView: number[]
  readIntersection: number[] | null
  cssReadState: number | null
  computedValue: string
  fontZeroAdvance: number
  hitTest: Handle
  accessibilityName: [string, string]
  domRoute: number
  focus: [previous: Handle, next: Handle, visible: boolean]
  focused: [node: Handle, visible: boolean]
  cssViewTransition: boolean
  selection: number
  windowsControl: [number, number]
  listItemFrame: PeachRect & { measured: boolean }
  listPlan: PeachListPlan | null
  uiMeasure: NativeMeasurement
  uiMeasureLayout: PeachRect | null
  drainEvents: NativeEvent[]
  drainHostEvents: PeachEvent[]
  nodeEventListener: number
  drainEventRecords: number
  domText: number
  now: number
  prepareCommitSlots: boolean | undefined
  diagnosticsEnabled: boolean
  diagnosticsMark: boolean
  diagnosticsMetadata: undefined
  diagnosticsDestination: undefined
  profilerStart: boolean
  profilerStop: Record<string, unknown> | null
  profilerIsActive: boolean
  profilerPresentationMarker: Promise<Record<string, unknown>> | null
  profilerSnapshot: Record<string, unknown> | null
  profilerOverlay: boolean
  timer: number
  animationFrame: number
  socketOpen: number
  resourceCreate: number
  platformValue: string
  addRecognizer: Handle
  nestedScroll: NestedScrollResult
  gestureCurrentResponder: number
}
export type NativeResult<K extends string> = K extends keyof Results ? Results[K] : void

type Value =
  | number
  | AnyHybridObject
  | bigint
  | string
  | Uint8Array
  | ((update: MarkdownUpdate) => void)
  | typeof publishKeyboardEvent
  | ((event: PeachEvent) => void)
  | ((time: number) => void)
  | ((time: number, deadline: number) => void)
  | boolean
  | ((geometry: Results['uiMeasure']) => void)
  | ((event: NativeNestedEvent) => ReturnType<NestedScrollHandler>)
  | ((event: Uint8Array) => ReturnType<NestedScrollHandler>)
  | ((...call: FocusCall) => boolean)
  | ((key: string, modifiers: number) => boolean)

declare global {
  function __peachCall(
    op: 'applyAndroidCommit',
    commands: Uint32Array,
    payload: Uint8Array,
  ): Uint32Array
  function __peachCall(op: 'linuxIFrameRelease' | 'webViewRelease', node: PeachNode): void
  function __peachCall(op: 'gpuAPI'): GPU
  function __peachCall(
    op: 'gpuCanvas',
    node: PeachNode,
    canvas: object,
  ): GPUCanvasContext | null
  function __peachCall(op: 'resetGPUCanvas', context: GPUCanvasContext): void
  function __peachCommit<K extends string>(op: number, ...args: Value[]): NativeResult<K>
  function __peachCommit(rows: Uint32Array, bytes: Uint8Array, words: number): Uint32Array
  function __peachCall<K extends string>(op: K, ...args: Value[]): NativeResult<K>
  var peachLoadBlob: ((resource: number, url: string) => void) | undefined
}

// PeachCoreOp.h names each op
const coreOpCodes: Record<string, number> = {}

const unpackHandle = (id: Handle) =>
  typeof id === 'number'
    ? id
    : typeof id === 'string'
      ? Number(id)
      : handleOf(id[0], id[1])

const deviceArgs = (device: PeachDevice) => [
  device.width,
  device.height,
  device.scale,
  device.safeTop,
  device.safeRight,
  device.safeBottom,
  device.safeLeft,
  Number(device.dark),
  ...device.cornerRadii,
]
export function publishKeyboardEvent(name: KeyboardEventName, event: KeyboardEvent) {
  dispatchKeyboardEvent(name, event)
  globalThis.__peachCallJSModule?.('RCTDeviceEventEmitter', 'emit', [name, event])
}

const nativeEventCodes = new WeakMap<object, Set<number>>()

function isNativeEventCode<T extends Record<string, number>>(
  table: T,
  code: number,
): code is T[keyof T] {
  let codes = nativeEventCodes.get(table)
  if (!codes) {
    codes = new Set(Object.values(table))
    nativeEventCodes.set(table, codes)
  }
  return codes.has(code)
}

function nativeEventCode<T extends Record<string, number>>(
  table: T,
  code: number,
): T[keyof T] | undefined {
  return isNativeEventCode(table, code) ? code : undefined
}

type NativeCore = PeachCore &
  PeachHtmlGeometry &
  Required<Pick<PeachCore, 'styleViewport' | 'observeStyleViewport' | 'mediaMatch'>> & {}

const rectAt = (values: number[], at: number): PeachRect => ({
  x: values[at]!,
  y: values[at + 1]!,
  width: values[at + 2]!,
  height: values[at + 3]!,
})

export type NativeCoreOperate = <K extends string>(
  op: number,
  ...args: Value[]
) => NativeResult<K>

export type NativeSurfaceBridge = Pick<
  NativeCore,
  'styleViewport' | 'observeStyleViewport'
> & {
  call: typeof __peachCall
  commit: (commands: Uint32Array, payload: Uint8Array, results: number) => Uint32Array
  operate?: NativeCoreOperate
  requestFrame?: () => void
}

export function createNativeCore(
  platform: 'ios' | 'macos' | 'android' | 'linux' | 'windows' = 'ios',
  plainAndroid = false,
  bridge?: NativeSurfaceBridge,
): NativeCore {
  const binary = platform === 'ios' || platform === 'linux' || platform === 'windows'
  const desktop = platform === 'linux' || platform === 'windows'
  const { wgsl } = skinRippleProgram()
  installSkinFrameCapture((element) => {
    if (
      element &&
      'node' in element &&
      typeof element.node === 'number' &&
      element.node !== 0
    )
      __peachCall('skinRipple', element.node, wgsl, skinRippleDuration)
    return undefined
  })
  if (platform === 'ios') {
    installSkinShaderPrewarm((source, byteLength, backdrop) => {
      __peachCall('layerShader', 0, source, backdrop ? 'live' : false, byteLength, false)
    })
  }
  if (!desktop) {
    Object.defineProperty(navigator, 'gpu', {
      configurable: true,
      get: () => __peachCall('gpuAPI'),
    })
  }
  const call = <K extends string>(op: K, ...args: Value[]) =>
    binary
      ? (bridge?.operate ?? __peachCommit)<K>((coreOpCodes[op] ??= opCode(op)), ...args)
      : (bridge?.call ?? __peachCall)(op, ...args)
  if (platform === 'macos')
    globalThis.peachLoadBlob ??= (resource, url) =>
      void fetch(url)
        .then((response) => response.bytes())
        .then(
          (bytes) => __peachCall('resourceData', resource, bytes),
          () => __peachCall('resourceData', resource, new Uint8Array()),
        )
  if (!desktop && platform !== 'android')
    nodeEvents.subscribe = (node, kind, handler) => {
      const subscription = __peachCall('nodeEventListener', node, kind, handler)
      return () => __peachCall('nodeEventListener', node, subscription)
    }
  const eventBytes = desktop ? new Uint8Array(EVENT_BYTES * EVENT_CAP) : undefined
  const eventView = eventBytes && new DataView(eventBytes.buffer)
  const transaction: PeachTxn = {
    create: (kind) => unpackHandle(call('create', kind)),
    insert: (parent, child, before) => call('insert', parent, child, before),
    remove: (node) => call('remove', node),
    release: (node) => call('release', node),
    setStyle: (node, record, replace) =>
      call('setStyle', node, record, Number(replace ?? false)),
    setCssElement: (node, record) => call('setCssElement', node, record),
    setCssSheet: (op, id, position, record) =>
      call('setCssSheet', op, id, position, record),
    setVector: (node, record) => call('setVector', node, record),
    setText: (node, text) => call('setText', node, text),
    setAccessibility: (node, record) => call('setAccessibility', node, record),
    setPolyline: (node, line) => call('setPolyline', node, polylineRecord(line)),
    setImage: (node, resource) => call('setImage', node, resource),
    setScroll: (node, props) =>
      call(
        'setScroll',
        node,
        platform === 'android' ? JSON.stringify(props) : scrollRecord(props),
      ),
    setList: (node, props) => call('setList', node, packedListRecord(props)),
    bindList: (node, index) => call('bindList', node, index),
    setParagraph: (node, props) =>
      call(
        'setParagraph',
        node,
        platform === 'android' ? JSON.stringify(props) : paragraphRecord(props),
      ),
    observe: (node, bits) => call('observe', node, bits),
    setFocus: (node, flags, tabIndex) => call('setFocus', node, flags, tabIndex),
    addRecognizer: (node, desc) =>
      unpackHandle(call('addRecognizer', node, recognizerRecord(desc))),
    setRecognizer: (recognizer, desc) =>
      call('setRecognizer', recognizer, recognizerRecord(desc)),
    removeRecognizer: (recognizer) => call('removeRecognizer', recognizer),
    commit: () => call('commit'),
    abandon: () => call('abandon'),
  }
  const core: NativeCore = {
    abiVersion: call('abiVersion'),
    extension: (name) => call('extension', name),
    styleSchema: () => call('styleSchema'),
    createSurface: (device) =>
      platform === 'android'
        ? __peachCall('createSurface', Number(plainAndroid))
        : call('createSurface', ...deviceArgs(device)),
    setDevice: (_surface, device) => call('setDevice', ...deviceArgs(device)),
    setRoot: (_surface, root) => call('setRoot', root),
    destroySurface: () => call('destroySurface'),
    begin() {
      call('begin')
      return transaction
    },
    applyCommit: (_surface, commands, payload, results) =>
      platform === 'android'
        ? __peachCall('applyAndroidCommit', commands, payload)
        : (bridge?.commit ?? __peachCommit)(commands, payload, results),
    focus(_surface, node, origin) {
      const [previous, next, visible] = call('focus', node, origin)
      return { previous: unpackHandle(previous), next: unpackHandle(next), visible }
    },
    hitTest: (x: number, y: number, _surface: PeachSurface, root = 0) =>
      unpackHandle(call('hitTest', x, y, root)),
    accessibilityName(node) {
      const [name, description] = call('accessibilityName', node)
      return { name, description }
    },
    domRoute: (target, type, flags, out, related = 0) =>
      call('domRoute', target, type, flags, out, related),
    focused() {
      const [node, visible] = call('focused')
      return { node: unpackHandle(node), visible }
    },
    cssState: (_surface, node, set, clear) => call('cssState', node, set, clear),
    cssReadState: (node) => call('cssReadState', node) ?? 0,
    cssViewTransition: (_surface, stage, onFinish, types) =>
      platform === 'ios' &&
      (onFinish
        ? types?.length
          ? call('cssViewTransition', stage, onFinish, types.join(' '))
          : call('cssViewTransition', stage, onFinish)
        : call('cssViewTransition', stage)),
    selection: (_surface, command, request, reply) =>
      call('selection', command, request, reply),
    ...(!desktop && {
      gpuCanvas: (node, canvas) => __peachCall('gpuCanvas', node, canvas),
      resetGPUCanvas: (context) => __peachCall('resetGPUCanvas', context),
    }),
    localStorage:
      platform === 'ios'
        ? {
            length: () => Number(call('localStorage', 'length')),
            key: (index) => {
              const key = call('localStorage', 'key', index)
              return typeof key === 'string' ? key : null
            },
            get: (name) => {
              const value = call('localStorage', 'get', name)
              return typeof value === 'string' ? value : null
            },
            set: (key, value) => {
              call('localStorage', 'set', key, value)
            },
            remove: (key) => {
              call('localStorage', 'remove', key)
            },
            clear: () => {
              call('localStorage', 'clear')
            },
          }
        : undefined,
    cssMaskSupports: (property, value) => call('cssMaskSupports', property, value),
    cssAnimate: (node, frames, timing) =>
      call(
        'cssAnimate',
        node,
        frames,
        timing.easing,
        timing.duration,
        timing.delay,
        timing.iterations,
        timing.direction,
        timing.fill,
      ),
    cssAnimation: (node, id, command, value) =>
      call('cssAnimation', node, id, command, value),
    animationTimes: (node) => call('animationTimes', node),
    nodeBoundingClientRect: (node) => call('nodeBoundingClientRect', node),
    nodeFrame: (node) => call('nodeFrame', node),
    listPlan: (node, sequence) => call('listPlan', node, sequence),
    nodeVector: (node) => call('nodeVector', node),
    computedStyle: (node) => call('computedStyle', node),
    querySelector: (node, query, selector, compile) =>
      call('querySelector', node, query, compile(selector, call('styleSchema'))).map(
        unpackHandle,
      ),
    nodeContentSize: (node) => call('nodeContentSize', node) ?? undefined,
    nodeClientRects(node) {
      const values = call('nodeClientRects', node)
      return Array.from({ length: values.length / 4 }, (_, index) =>
        rectAt(values, index * 4),
      )
    },
    nodeGeometry(node) {
      const values = call('nodeGeometry', node)
      if (!values) throw new PeachError(PeachStatus.state, 'node has no geometry')
      return {
        clientRect: rectAt(values, 0),
        offsetRect: rectAt(values, 4),
        contentBox: rectAt(values, 8),
        offsetParent: unpackHandle([values[12]!, values[13]!]),
        clientLeft: values[14]!,
        clientTop: values[15]!,
        clientWidth: values[16]!,
        clientHeight: values[17]!,
        scrollLeft: values[18]!,
        scrollTop: values[19]!,
        scrollWidth: values[20]!,
        scrollHeight: values[21]!,
      }
    },
    ...((platform === 'macos' || platform === 'ios') && {
      resizeBox: (node: PeachNode) => call('resizeBox', node),
    }),
    ...(platform === 'ios' && {
      documentDirection: (dir: string) => __peachCall('documentDirection', dir),
    }),
    styleViewport: bridge?.styleViewport ?? styleViewport,
    observeStyleViewport: bridge?.observeStyleViewport ?? observeStyleViewport,
    pointerType: () =>
      platform === 'ios' || platform === 'android' ? undefined : 'mouse',
    ...((binary || plainAndroid) && {
      openLink: (href: string) => {
        if (platform === 'android') __peachCall('openURL', href)
        else call('openDOMLink', href)
      },
      requestFrame: bridge?.requestFrame ?? (() => __peachCall('requestFrame')),
    }),
    ...(platform === 'android' && {
      supportsInput: supportsAndroidInput,
      configureInput: configureAndroidInput,
      configureSelect: configureAndroidSelect,
      configurePresentation: configureAndroidPresentation,
      presentationContentSlot: false,
      clearPresentation: releaseNativeContainer,
      clearDOMControl(node: PeachNode) {
        clearAndroidInput(node)
        releaseNativeContainer(node)
      },
      iframeContainer: androidIFrameContainer,
      observeNativeContainer(
        node: PeachNode,
        spec: Parameters<typeof observeNativeContainer>[1],
        previous?: Parameters<typeof observeNativeContainer>[1],
      ) {
        observeNativeContainer(node, spec)
        if (!sameContainerSpec(spec, previous))
          sendNativeContainer(node, spec.kind, containerSpecPayload(spec, previous))
      },
      releaseNativeContainer,
    }),
    ...((desktop || platform === 'macos') && {
      configureInput: configureDesktopInput,
      clearDOMControl(node: PeachNode) {
        clearDesktopInput(node)
        if (platform === 'windows') __peachCall('removeWindowsControl', node)
      },
      animateScroll: (node: PeachNode, x: number, y: number) =>
        __peachCall('animateScroll', node, x, y),
    }),
    ...(platform === 'windows' && {
      iframeContainer,
      observeNativeContainer(
        node: PeachNode,
        spec: Parameters<typeof observeNativeContainer>[1],
        previous?: Parameters<typeof observeNativeContainer>[1],
      ) {
        observeNativeContainer(node, spec)
        if (!sameContainerSpec(spec, previous))
          sendNativeContainer(node, spec.kind, containerSpecPayload(spec, previous))
      },
      releaseNativeContainer(node: PeachNode) {
        releaseNativeContainer(node)
        __peachCall('removeWindowsControl', node)
      },
    }),
    ...((platform === 'linux' || platform === 'macos') && {
      configurePresentation: configureDesktopPresentation,
      clearPresentation: clearDesktopPresentation,
      iframeContainer,
      observeNativeContainer(
        node: PeachNode,
        spec: Parameters<typeof observeNativeContainer>[1],
        previous?: Parameters<typeof observeNativeContainer>[1],
      ) {
        observeNativeContainer(node, spec)
        if (!sameContainerSpec(spec, previous))
          sendNativeContainer(node, spec.kind, containerSpecPayload(spec, previous))
      },
      releaseNativeContainer(node: PeachNode) {
        releaseNativeContainer(node)
        __peachCall(platform === 'linux' ? 'linuxIFrameRelease' : 'webViewRelease', node)
      },
    }),
    ...(platform === 'ios' &&
      call('extension', 'direct-scroll-reports-v1') === 1 && {
        observeScrollReport: (node: PeachNode, report: ScrollReportHandler | null) =>
          __peachCall('observeScrollReport', node, report),
        scrollReportInteraction: () => __peachCall('scrollReportInteraction'),
      }),
    ...(platform === 'ios' && {
      prepareCommitSlots: (count: number) =>
        __peachCall('prepareCommitSlots', count) !== false,
    }),
    ...((platform === 'ios' || platform === 'macos') && {
      videoState: (node: PeachNode) => __peachCall('videoState', node),
      videoCommand: (node: PeachNode, name: 'play' | 'pause' | 'seek', time?: number) =>
        __peachCall('containerCommand', node, name, JSON.stringify({ time })),
    }),
    ...((binary || platform === 'macos' || platform === 'android') && {
      setFocusClient(client: PeachFocusClient | null) {
        if (!client) return call('setFocusClient')
        call('setFocusClient', (...focusCall: FocusCall) => {
          if (focusCall[0] === 'key')
            return client.key(unpackHandle(focusCall[1]), focusCall[2])
          if (focusCall[0] === 'text')
            return client.text(
              unpackHandle(focusCall[1]),
              focusCall[2],
              focusCall[3],
              focusCall[4],
            )
          if (focusCall[0] === 'focus') {
            const [, previous, next, visible] = focusCall
            client.focus({
              previous: unpackHandle(previous),
              next: unpackHandle(next),
              visible,
            })
          } else if (focusCall[0] === 'close') client.close(unpackHandle(focusCall[1]))
          else client.activate(unpackHandle(focusCall[1]))
          return false
        })
      },
    }),
    ...(binary
      ? ({
          fontZeroAdvance: (family, size, weight, italic) =>
            call('fontZeroAdvance', family, size, weight, italic),
          ...(platform === 'ios' && {
            animateScroll: (node: PeachNode, x: number, y: number) =>
              __peachCall('scrollTo', node, x, y, 1),
            configureSelect,
            configureInput,
            configureProgress,
            configureDisclosure,
            configurePresentation,
            clearDOMControl: clearControl,
            clearPresentation: clearControl,
            iframeContainer,
            queueNativeContainer,
            observeNativeContainer,
            releaseNativeContainer,
          }),
        } satisfies Pick<
          PeachCore,
          | 'fontZeroAdvance'
          | 'animateScroll'
          | 'configureSelect'
          | 'configureInput'
          | 'configureProgress'
          | 'configureDisclosure'
          | 'configurePresentation'
          | 'clearDOMControl'
          | 'clearPresentation'
          | 'iframeContainer'
          | 'queueNativeContainer'
          | 'observeNativeContainer'
          | 'releaseNativeContainer'
        >)
      : {}),
    scrollTo: (node, x, y, allowOverflow = false) =>
      call('setScrollOffset', node, x, y, Number(allowOverflow)),
    setNestedScrollHandler(handler) {
      call(
        'setNestedScrollHandler',
        !handler
          ? 0
          : platform === 'ios' || platform === 'macos' || platform === 'linux'
            ? (event: Uint8Array) =>
                handler(
                  nestedEvent(
                    new DataView(event.buffer, event.byteOffset, event.byteLength),
                    0,
                  ),
                )
            : (event: NativeNestedEvent) =>
                handler({
                  ...event,
                  target: Number(event.target),
                  parent: Number(event.parent),
                  child: Number(event.child),
                }),
      )
    },
    nestedScroll: (request) => call('nestedScroll', nestedRequest(request)),
    pointer: (_surface, ...args) => call('pointer', ...args),
    pointers: (_surface, phase, points, time) =>
      call(
        'pointers',
        phase,
        binary ? pointerRecord(points) : JSON.stringify({ points }),
        time,
      ),
    hover: (_surface, ...args) => call('hover', ...args),
    domText: (node, command, request, reply) =>
      call('domText', node, command, request, reply),
    wheelResolve: (_surface, held, prevented) =>
      call('wheelResolve', held, Number(prevented)),
    drainEvents() {
      if (platform === 'android')
        return dispatchNativeNodeEvents(
          __peachCall('drainEvents').map((event) =>
            event.type === 5
              ? {
                  ...event,
                  node: Number(event.node),
                  recognizer: Number(event.recognizer),
                }
              : { ...event, node: Number(event.node) },
          ),
        )
      if (!eventBytes || !eventView)
        return (bridge?.call ?? __peachCall)('drainHostEvents', publishKeyboardEvent)
      const events: PeachEvent[] = []
      for (;;) {
        const count = call('drainEventRecords', eventBytes)
        readEvents(eventView, 0, count, events, nativeEventCode)
        if (count < EVENT_CAP) break
      }
      return dispatchNativeNodeEvents(events)
    },
    setRecognizerState: (recognizer, state, pointers) =>
      call('setRecognizerState', recognizer, state, pointers ?? -1),
    resourceCreate: (url) => call('resourceCreate', url),
    resourceRelease: (resource) => call('resourceRelease', resource),
    observeIntersection: (id, target, root, margins, percentSides, thresholds) =>
      call(
        'observeIntersection',
        id,
        target,
        root,
        new Uint8Array(
          Float64Array.from([...margins, percentSides, ...thresholds]).buffer,
        ),
      ),
    unobserveIntersection: (id) => call('unobserveIntersection', id),
    computedValue: (node, property) => call('computedValue', node, property),
    readIntersection(id) {
      const values = call('readIntersection', id)
      if (!values) throw new PeachError(PeachStatus.staleHandle, 'readIntersection')
      return {
        bounds: rectAt(values, 0),
        intersection: rectAt(values, 4),
        root: rectAt(values, 8),
        ratio: values[12]!,
        intersecting: values[13] !== 0,
      }
    },
    scrollIntoView(node, block, inline) {
      const values = call('scrollIntoView', node, block, inline)
      return Array.from({ length: values.length / 4 }, (_, index) => ({
        node: unpackHandle([values[index * 4]!, values[index * 4 + 1]!]),
        x: values[index * 4 + 2]!,
        y: values[index * 4 + 3]!,
      }))
    },
    mediaMatch(query) {
      const matches = call('mediaMatch', query)
      if (matches === null) throw new PeachError(PeachStatus.invalid, 'mediaMatch')
      return matches
    },
    resourceRead(resource) {
      const info = call('resourceRead', resource)
      if (!info) throw new PeachError(PeachStatus.staleHandle, 'stale resource')
      return resourceInfo(...info)
    },
    motion: (node, kernel, output, scroll) =>
      call(
        'motion',
        node,
        motionRecord(kernel, output),
        output,
        scroll?.node ?? 0,
        scroll?.axis === 'x' ? 1 : 0,
      ),
    frame: (_surface, time) => {
      if (platform !== 'android') call('frame', time)
    },
    font: async (bytes, family) => call('font', bytes, family ?? ''),
    destroy: () => call('destroy'),
  }
  return attachNativeValues(
    core,
    bridge && ((field) => BigInt(call('platformValue', field))),
  )
}
