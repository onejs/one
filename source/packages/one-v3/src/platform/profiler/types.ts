import type { ComponentType } from 'react'

export type OneProfilerOverlayPosition =
  | 'top-right'
  | 'top-left'
  | 'bottom-right'
  | 'bottom-left'

// which interactions record performance spans: 'auto' resolves every target,
// 'explicit' keeps element interactions only under a data-one-id, 'off' records none
export type OneProfilerInteractions = 'auto' | 'explicit' | 'off'

// the HTML data attributes a performance span resolves its target from
export type OneInteractionTargetProps = {
  'data-one-id'?: string
  'data-one-ignore'?: boolean | 'true' | 'false'
}

export type OneProfilerStartOptions = {
  interactions?: OneProfilerInteractions
  durationMs?: number
  sampleJs?: boolean
  react?: boolean
  telemetry?: boolean
  outputDir?: string
  prefix?: string
}

export type OneProfilerOverlayOptions = {
  position?: OneProfilerOverlayPosition
  expanded?: boolean
}

export type OneProfilerOverlayProps = OneProfilerOverlayOptions & {
  enabled?: boolean
}

export type OneProfilerPhases = {
  jsTaskMs: number
  reactCommitMs: number
  mountMs: number
  layoutMs: number
  cssMs: number
  textMs: number
  markdownMs: number
  imageMs: number
  caCommitMs: number
  tableMs: number
  scrollMs: number
  inputMs: number
  drawingMs: number
  otherMs: number
}

export type OneProfilerJsTier =
  | 'aot'
  | 'interpreter'
  | 'baseline'
  | 'dfg'
  | 'ftl'
  | 'host'
  | 'native'
  | 'regexp'
  | 'wasm'
  | 'unknown'

export type OneProfilerJsTiers = {
  aot: number
  interpreter: number
  interpreterBuiltin: number
  jit: number
  host: number
  native: number
  regexp: number
  wasm: number
  unknown: number
}

export type OneProfilerFunctionEntry = {
  name: string
  url: string
  line: number
  column: number
  tier?: OneProfilerJsTier
  builtin?: boolean
  selfMs: number
  totalMs: number
  selfSamples: number
  totalSamples: number
  selfPct: number
}

export type OneProfilerTelemetryFunctionEntry = {
  name: string
  url: string
  line: number
  column: number
  samples: number
  selfSamples?: number
  tier?: OneProfilerJsTier
  builtin?: boolean
}

export type OneProfilerReactComponentEntry = {
  name: string
  commits: number
  renders: number
  totalMs: number
  maxMs: number
}

// a main thread frame named on the device as image`symbol, with the busy samples that held it
type OneProfilerNativeEntry = {
  name: string
  samples: number
}

// a main thread turn of 16 ms or more: its phase split and the native backtrace taken at 16 ms, leaf first
export type OneProfilerStall = {
  startWallMs?: number
  durationMs: number
  phase: string
  phases: OneProfilerPhases
  route: string
  idle: boolean
  nativeStack: string[]
  // share of the stall past its first 6 ms the main thread spent on a cpu. near 0 means it was
  // blocked, preempted or suspended, and the backtrace shows where it waited rather than work
  mainCpuShare?: number
  // rolling telemetry with js sampling: the js sampled inside the stall itself
  jsSamples?: number
  topJsFunctions?: OneProfilerTelemetryFunctionEntry[]
}

// one javascript to native crossing on the main thread that carried over 256 KB or took over 4 ms, with the backtrace of its caller leaf first
export type OneProfilerBridgeCall = {
  wallMs?: number
  op: string
  bytes: number
  durationMs: number
  route: string
  idle: boolean
  nativeStack: string[]
}

// idle means no finger down, no scroll in progress, and no input for a second
export type OneProfilerInteraction = {
  idle: boolean
  touching: boolean
  scrolling: boolean
  sinceInputMs: number | null
}

// main thread cost while idle or interacting, per second spent in that state
export type OneProfilerStateBudget = {
  seconds: number
  busyMsPerSec: number
  droppedFrames: number
  commitsPerSec: number
}

export type OneProfilerBudgetAlarmKind =
  | 'idleBurn'
  | 'bridgePayload'
  | 'renderStorm'
  | 'swiftUIHostBloat'

// a budget the window broke, as a title and a plain-English detail
export type OneProfilerBudgetAlarm = {
  kind: OneProfilerBudgetAlarmKind
  title: string
  detail: string
}

export type OneProfilerBudget = {
  idle: OneProfilerStateBudget
  interaction: OneProfilerStateBudget
  alarms: OneProfilerBudgetAlarm[]
}

export type OnePerfSpanKind = 'scroll' | 'navigate' | 'tap' | 'type' | 'sheet' | 'idle'

export type OnePerfSpanTargetSource = 'data-one-id' | 'id' | 'testID' | 'route'

// one completed interaction, or an idle window with none, measured from trigger to settle
export type OnePerfSpan = {
  kind: OnePerfSpanKind
  route: string
  target?: string
  targetSource?: OnePerfSpanTargetSource
  startWallMs: number
  durationMs: number
  frames: number
  fps: number
  droppedFrames: number
  longestFrameMs: number
  mainThreadBusyMs: number
  phases: OneProfilerPhases
  worstStall:
    | (Pick<OneProfilerStall, 'durationMs' | 'phase'> & Partial<OneProfilerStall>)
    | null
}

export type OneProfilerStallFields = {
  turnsOver4ms: number
  turnsOver8ms: number
  turnsOver16ms: number
  // what ran during slow turns' time outside every named phase, from one backtrace per turn
  otherCauses: { cause: string; ms: number; turns: number; nativeStack: string[] }[]
  worstStall: OneProfilerStall | null
  slowBridgeCalls: OneProfilerBridgeCall[]
  slowBridgeTotal: number
  budget: OneProfilerBudget
}

export type OneProfileReport = OneProfilerStallFields & {
  spans: OnePerfSpan[]
  schema: number
  bundleId: string
  build: string
  executableUUID: string
  route: string
  startWallMs: number
  durationMs: number
  frames: number
  droppedFrames: number
  fps: number
  longestFrameMs: number
  mainThreadBusyMs: number
  mainThreadBusyPct: number
  jsMs: number
  nativeMs: number
  phases: OneProfilerPhases
  jsSamples: number
  jsTiers?: OneProfilerJsTiers
  topJsFunctions: OneProfilerFunctionEntry[]
  topJsCallers?: OneProfilerFunctionEntry[]
  topInterpretedJsFunctions?: OneProfilerFunctionEntry[]
  reactCommits: number
  topReactComponents: OneProfilerReactComponentEntry[]
  nativeSamples: number
  topNativeSelf: OneProfilerNativeEntry[]
  topNativeInclusive: OneProfilerNativeEntry[]
  topNativeStacks: OneProfilerNativeEntry[]
  files: {
    cpuprofile: string
    trace: string
    summary: string
  }
}

export type OneProfilerSnapshot = {
  active: boolean
  overlayVisible: boolean
  fps: number
  droppedFrames: number
  mainThreadBusyMs: number
  mainThreadBusyPct: number
  jsMs: number
  nativeMs: number
  phases: OneProfilerPhases
  topOffender: string
  route: string
  topReactComponents: OneProfilerReactComponentEntry[]
  interaction: OneProfilerInteraction
  // the last ten seconds
  budget: OneProfilerBudget
  // the most recently completed interaction span, also while only the overlay is shown
  lastSpan: OnePerfSpan | null
}

type DeviceConditions = {
  thermalState: 'nominal' | 'fair' | 'serious' | 'critical' | 'unknown'
  isLowPowerModeEnabled: boolean
}

export type OneProfilerTelemetrySnapshot = Pick<
  OneProfileReport,
  | 'executableUUID'
  | 'route'
  | 'startWallMs'
  | 'durationMs'
  | 'fps'
  | 'droppedFrames'
  | 'longestFrameMs'
  | 'jsMs'
  | 'nativeMs'
  | 'phases'
  | 'jsSamples'
  | 'jsTiers'
  | 'reactCommits'
  | 'topReactComponents'
  | 'nativeSamples'
  | 'topNativeSelf'
  | 'topNativeInclusive'
  | 'topNativeStacks'
  | 'spans'
> &
  OneProfilerStallFields & {
    stalledTurns: number
    longestTurnMs: number
    interaction: OneProfilerInteraction
    deviceConditions?: DeviceConditions & {
      changes: (DeviceConditions & { offsetMs: number })[]
    }
    topJsFunctions: OneProfilerTelemetryFunctionEntry[]
    topInterpretedJsFunctions?: OneProfilerTelemetryFunctionEntry[]
  }

export type OneProfilerApi = {
  start(options?: OneProfilerStartOptions): boolean
  stop(
    options?: Pick<OneProfilerStartOptions, 'outputDir' | 'prefix'>,
  ): OneProfileReport | null
  isActive(): boolean
  snapshot(): OneProfilerSnapshot
  takeTelemetrySnapshot(): Promise<OneProfilerTelemetrySnapshot | null>
  showOverlay(options?: OneProfilerOverlayOptions): boolean
  hideOverlay(): boolean
  toggleOverlay(options?: OneProfilerOverlayOptions): boolean
  Overlay: ComponentType<OneProfilerOverlayProps>
}
