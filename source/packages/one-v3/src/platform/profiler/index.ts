import { useEffect } from 'react'
import type {
  OnePerfSpan,
  OnePerfSpanKind,
  OnePerfSpanTargetSource,
  OneProfileReport,
  OneProfilerApi,
  OneProfilerBudget,
  OneProfilerBudgetAlarm,
  OneProfilerBudgetAlarmKind,
  OneProfilerFunctionEntry,
  OneProfilerJsTier,
  OneProfilerJsTiers,
  OneProfilerOverlayOptions,
  OneProfilerOverlayProps,
  OneProfilerInteraction,
  OneProfilerPhases,
  OneProfilerSnapshot,
  OneProfilerStall,
  OneProfilerStallFields,
  OneProfilerStartOptions,
  OneProfilerStateBudget,
  OneProfilerTelemetryFunctionEntry,
  OneProfilerTelemetrySnapshot,
} from './types'

export type {
  OneInteractionTargetProps,
  OneProfileReport,
  OneProfilerApi,
  OneProfilerBridgeCall,
  OneProfilerBudget,
  OneProfilerBudgetAlarm,
  OneProfilerBudgetAlarmKind,
  OneProfilerFunctionEntry,
  OneProfilerInteraction,
  OneProfilerInteractions,
  OneProfilerJsTier,
  OneProfilerJsTiers,
  OnePerfSpan,
  OnePerfSpanKind,
  OnePerfSpanTargetSource,
  OneProfilerOverlayOptions,
  OneProfilerOverlayPosition,
  OneProfilerOverlayProps,
  OneProfilerPhases,
  OneProfilerReactComponentEntry,
  OneProfilerSnapshot,
  OneProfilerStall,
  OneProfilerStartOptions,
  OneProfilerStateBudget,
  OneProfilerTelemetryFunctionEntry,
  OneProfilerTelemetrySnapshot,
} from './types'

type NativeCall = (op: string, ...args: unknown[]) => unknown

// only the ios host runs the profiler; elsewhere each call answers as with no profiler
function nativeCall(): NativeCall | null {
  if (process.env.ONE_PLATFORM !== 'ios') return null
  const fn: unknown = Reflect.get(globalThis, '__peachCall')
  if (typeof fn !== 'function') return null
  return (...args) => Reflect.apply(fn, globalThis, args)
}

function emptyPhases(): OneProfilerPhases {
  return {
    jsTaskMs: 0,
    reactCommitMs: 0,
    mountMs: 0,
    layoutMs: 0,
    cssMs: 0,
    textMs: 0,
    markdownMs: 0,
    imageMs: 0,
    caCommitMs: 0,
    tableMs: 0,
    scrollMs: 0,
    inputMs: 0,
    drawingMs: 0,
    otherMs: 0,
  }
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return Boolean(value) && typeof value === 'object' && !Array.isArray(value)
}

function num(value: unknown): number {
  return typeof value === 'number' && Number.isFinite(value) ? value : 0
}

function str(value: unknown): string {
  return typeof value === 'string' ? value : ''
}

function parsePhases(value: unknown): OneProfilerPhases {
  if (!isRecord(value)) return emptyPhases()
  return {
    jsTaskMs: num(value.jsTaskMs),
    reactCommitMs: num(value.reactCommitMs),
    mountMs: num(value.mountMs),
    layoutMs: num(value.layoutMs),
    cssMs: num(value.cssMs),
    textMs: num(value.textMs),
    markdownMs: num(value.markdownMs),
    imageMs: num(value.imageMs),
    caCommitMs: num(value.caCommitMs),
    tableMs: num(value.tableMs),
    scrollMs: num(value.scrollMs),
    inputMs: num(value.inputMs),
    drawingMs: num(value.drawingMs),
    otherMs: num(value.otherMs),
  }
}

function parseSnapshot(value: unknown): OneProfilerSnapshot {
  if (!isRecord(value)) {
    return {
      active: false,
      overlayVisible: false,
      fps: 0,
      droppedFrames: 0,
      mainThreadBusyMs: 0,
      mainThreadBusyPct: 0,
      jsMs: 0,
      nativeMs: 0,
      phases: emptyPhases(),
      topOffender: 'idle',
      route: 'unknown',
      topReactComponents: [],
      interaction: parseInteraction(null),
      budget: parseBudget(null),
      lastSpan: null,
    }
  }
  return {
    active: Boolean(value.active),
    overlayVisible: Boolean(value.overlayVisible),
    fps: num(value.fps),
    droppedFrames: num(value.droppedFrames),
    mainThreadBusyMs: num(value.mainThreadBusyMs),
    mainThreadBusyPct: num(value.mainThreadBusyPct),
    jsMs: num(value.jsMs),
    nativeMs: num(value.nativeMs),
    phases: parsePhases(value.phases),
    topOffender: str(value.topOffender) || 'idle',
    route: str(value.route) || 'unknown',
    topReactComponents: parseReactComponents(value.topReactComponents),
    interaction: parseInteraction(value.interaction),
    budget: parseBudget(value.budget),
    lastSpan: parseSpans([value.lastSpan])[0] ?? null,
  }
}

function parseReactComponents(value: unknown) {
  return Array.isArray(value)
    ? value.filter(isRecord).map((row) => ({
        name: str(row.name),
        commits: num(row.commits),
        renders: num(row.renders),
        totalMs: num(row.totalMs),
        maxMs: num(row.maxMs),
      }))
    : []
}

function parseNativeEntries(value: unknown) {
  return Array.isArray(value)
    ? value
        .filter(isRecord)
        .map((row) => ({ name: str(row.name), samples: num(row.samples) }))
    : []
}

function parseNativeSamples(value: Record<string, unknown>) {
  return {
    nativeSamples: num(value.nativeSamples),
    topNativeSelf: parseNativeEntries(value.topNativeSelf),
    topNativeInclusive: parseNativeEntries(value.topNativeInclusive),
    topNativeStacks: parseNativeEntries(value.topNativeStacks),
  }
}

function parseInteraction(value: unknown): OneProfilerInteraction {
  const row = isRecord(value) ? value : {}
  return {
    idle: row.idle !== false,
    touching: row.touching === true,
    scrolling: row.scrolling === true,
    sinceInputMs: typeof row.sinceInputMs === 'number' ? row.sinceInputMs : null,
  }
}

function parseStateBudget(value: unknown): OneProfilerStateBudget {
  const row = isRecord(value) ? value : {}
  return {
    seconds: num(row.seconds),
    busyMsPerSec: num(row.busyMsPerSec),
    droppedFrames: num(row.droppedFrames),
    commitsPerSec: num(row.commitsPerSec),
  }
}

const alarmKinds: readonly OneProfilerBudgetAlarmKind[] = [
  'idleBurn',
  'bridgePayload',
  'renderStorm',
  'swiftUIHostBloat',
]

function isAlarmKind(value: unknown): value is OneProfilerBudgetAlarmKind {
  return alarmKinds.some((kind) => kind === value)
}

function parseBudget(value: unknown): OneProfilerBudget {
  const row = isRecord(value) ? value : {}
  const alarms: OneProfilerBudgetAlarm[] = []
  if (Array.isArray(row.alarms))
    for (const alarm of row.alarms)
      if (isRecord(alarm) && isAlarmKind(alarm.kind))
        alarms.push({
          kind: alarm.kind,
          title: str(alarm.title),
          detail: str(alarm.detail),
        })
  return {
    idle: parseStateBudget(row.idle),
    interaction: parseStateBudget(row.interaction),
    alarms,
  }
}

function parseFrames(value: unknown): string[] {
  return Array.isArray(value)
    ? value.filter((frame): frame is string => typeof frame === 'string')
    : []
}

function parseStall(value: unknown): OneProfilerStall | null {
  if (!isRecord(value)) return null
  const startWallMs = num(value.startWallMs)
  return {
    ...(startWallMs > 0 ? { startWallMs } : {}),
    durationMs: num(value.durationMs),
    phase: str(value.phase),
    phases: parsePhases(value.phases),
    route: str(value.route),
    idle: value.idle === true,
    nativeStack: parseFrames(value.nativeStack),
    ...(typeof value.mainCpuShare === 'number'
      ? { mainCpuShare: value.mainCpuShare }
      : {}),
    ...(typeof value.jsSamples === 'number'
      ? {
          jsSamples: value.jsSamples,
          topJsFunctions: parseTelemetryFunctions(value.topJsFunctions),
        }
      : {}),
  }
}

function parseStallFields(value: Record<string, unknown>): OneProfilerStallFields {
  return {
    turnsOver4ms: num(value.turnsOver4ms),
    turnsOver8ms: num(value.turnsOver8ms),
    turnsOver16ms: num(value.turnsOver16ms),
    otherCauses: Array.isArray(value.otherCauses)
      ? value.otherCauses.filter(isRecord).map((row) => ({
          cause: str(row.cause),
          ms: num(row.ms),
          turns: num(row.turns),
          nativeStack: parseFrames(row.nativeStack),
        }))
      : [],
    worstStall: parseStall(value.worstStall),
    slowBridgeCalls: Array.isArray(value.slowBridgeCalls)
      ? value.slowBridgeCalls.filter(isRecord).map((row) => {
          const wallMs = num(row.wallMs)
          return {
            ...(wallMs > 0 ? { wallMs } : {}),
            op: str(row.op),
            bytes: num(row.bytes),
            durationMs: num(row.durationMs),
            route: str(row.route),
            idle: row.idle === true,
            nativeStack: parseFrames(row.nativeStack),
          }
        })
      : [],
    slowBridgeTotal: num(value.slowBridgeTotal),
    budget: parseBudget(value.budget),
  }
}

const spanKinds = new Set<string>(['scroll', 'navigate', 'tap', 'type', 'sheet', 'idle'])
const targetSources = new Set<string>(['data-one-id', 'id', 'testID', 'route'])

function isSpanKind(value: unknown): value is OnePerfSpanKind {
  return typeof value === 'string' && spanKinds.has(value)
}

function isTargetSource(value: unknown): value is OnePerfSpanTargetSource {
  return typeof value === 'string' && targetSources.has(value)
}

function parseSpans(value: unknown): OnePerfSpan[] {
  if (!Array.isArray(value)) return []
  return value.filter(isRecord).flatMap((row) => {
    if (!isSpanKind(row.kind)) return []
    const stall = isRecord(row.worstStall) ? row.worstStall : null
    return [
      {
        kind: row.kind,
        route: str(row.route),
        ...(typeof row.target === 'string' ? { target: row.target } : {}),
        ...(isTargetSource(row.targetSource) ? { targetSource: row.targetSource } : {}),
        startWallMs: num(row.startWallMs),
        durationMs: num(row.durationMs),
        frames: num(row.frames),
        fps: num(row.fps),
        droppedFrames: num(row.droppedFrames),
        longestFrameMs: num(row.longestFrameMs),
        mainThreadBusyMs: num(row.mainThreadBusyMs),
        phases: parsePhases(row.phases),
        worstStall:
          stall && num(stall.startWallMs) > 0
            ? parseStall(stall)
            : stall && { durationMs: num(stall.durationMs), phase: str(stall.phase) },
      },
    ]
  })
}

const jsTierSet = new Set<string>([
  'aot',
  'interpreter',
  'baseline',
  'dfg',
  'ftl',
  'host',
  'native',
  'regexp',
  'wasm',
  'unknown',
])

function isJsTier(value: unknown): value is OneProfilerJsTier {
  return typeof value === 'string' && jsTierSet.has(value)
}

function parseJsTiers(value: unknown): OneProfilerJsTiers | undefined {
  if (!isRecord(value)) return undefined
  return {
    aot: num(value.aot),
    interpreter: num(value.interpreter),
    interpreterBuiltin: num(value.interpreterBuiltin),
    jit: num(value.jit),
    host: num(value.host),
    native: num(value.native),
    regexp: num(value.regexp),
    wasm: num(value.wasm),
    unknown: num(value.unknown),
  }
}

function parseFunctionEntries(value: unknown): OneProfilerFunctionEntry[] {
  return Array.isArray(value)
    ? value.filter(isRecord).map((row) => ({
        name: str(row.name),
        url: str(row.url),
        line: num(row.line),
        column: num(row.column),
        ...(isJsTier(row.tier) ? { tier: row.tier } : {}),
        ...(row.builtin === true ? { builtin: true } : {}),
        selfMs: num(row.selfMs),
        totalMs: num(row.totalMs),
        selfSamples: num(row.selfSamples),
        totalSamples: num(row.totalSamples),
        selfPct: num(row.selfPct),
      }))
    : []
}

function parseTelemetryFunctions(value: unknown): OneProfilerTelemetryFunctionEntry[] {
  return Array.isArray(value)
    ? value.filter(isRecord).map((row) => ({
        name: str(row.name),
        url: str(row.url),
        line: num(row.line),
        column: num(row.column),
        samples: num(row.samples),
        ...(typeof row.selfSamples === 'number' ? { selfSamples: row.selfSamples } : {}),
        ...(isJsTier(row.tier) ? { tier: row.tier } : {}),
        ...(row.builtin === true ? { builtin: true } : {}),
      }))
    : []
}

function parseReport(value: unknown): OneProfileReport | null {
  if (!isRecord(value)) return null
  const files = isRecord(value.files) ? value.files : {}
  const jsTiers = parseJsTiers(value.jsTiers)
  const topJsFunctions = parseFunctionEntries(value.topJsFunctions)
  const topJsCallers = parseFunctionEntries(value.topJsCallers)
  const topInterpretedJsFunctions = parseFunctionEntries(value.topInterpretedJsFunctions)
  return {
    schema: num(value.schema),
    bundleId: str(value.bundleId),
    build: str(value.build),
    executableUUID: str(value.executableUUID),
    route: str(value.route),
    startWallMs: num(value.startWallMs),
    durationMs: num(value.durationMs),
    frames: num(value.frames),
    droppedFrames: num(value.droppedFrames),
    fps: num(value.fps),
    longestFrameMs: num(value.longestFrameMs),
    mainThreadBusyMs: num(value.mainThreadBusyMs),
    mainThreadBusyPct: num(value.mainThreadBusyPct),
    jsMs: num(value.jsMs),
    nativeMs: num(value.nativeMs),
    phases: parsePhases(value.phases),
    jsSamples: num(value.jsSamples),
    ...(jsTiers ? { jsTiers } : {}),
    topJsFunctions,
    ...(topJsCallers.length ? { topJsCallers } : {}),
    ...(topInterpretedJsFunctions.length ? { topInterpretedJsFunctions } : {}),
    reactCommits: num(value.reactCommits),
    topReactComponents: parseReactComponents(value.topReactComponents),
    ...parseNativeSamples(value),
    ...parseStallFields(value),
    spans: parseSpans(value.spans),
    files: {
      cpuprofile: str(files.cpuprofile),
      trace: str(files.trace),
      summary: str(files.summary),
    },
  }
}

function start(options?: OneProfilerStartOptions): boolean {
  const call = nativeCall()
  if (!call) return false
  return Boolean(
    options ? call('profilerStart', JSON.stringify(options)) : call('profilerStart'),
  )
}

function stop(
  options?: Pick<OneProfilerStartOptions, 'outputDir' | 'prefix'>,
): OneProfileReport | null {
  const call = nativeCall()
  if (!call) return null
  const result = options
    ? call('profilerStop', JSON.stringify(options))
    : call('profilerStop')
  return parseReport(result)
}

function isActive(): boolean {
  const call = nativeCall()
  return call ? Boolean(call('profilerIsActive')) : false
}

function snapshot(): OneProfilerSnapshot {
  const call = nativeCall()
  return parseSnapshot(call ? call('profilerSnapshot') : null)
}

function parseDeviceCondition(value: unknown):
  | {
      thermalState: 'nominal' | 'fair' | 'serious' | 'critical' | 'unknown'
      isLowPowerModeEnabled: boolean
    }
  | undefined {
  if (!isRecord(value) || typeof value.isLowPowerModeEnabled !== 'boolean') return
  const { thermalState, isLowPowerModeEnabled } = value
  if (
    thermalState === 'nominal' ||
    thermalState === 'fair' ||
    thermalState === 'serious' ||
    thermalState === 'critical' ||
    thermalState === 'unknown'
  )
    return { thermalState, isLowPowerModeEnabled }
}

function parseDeviceConditions(
  value: unknown,
): OneProfilerTelemetrySnapshot['deviceConditions'] {
  if (!isRecord(value) || !Array.isArray(value.changes)) return
  const initial = parseDeviceCondition(value)
  if (!initial) return
  const changes = []
  let previousOffset = 0
  for (const change of value.changes) {
    if (!isRecord(change)) return
    const state = parseDeviceCondition(change)
    const { offsetMs } = change
    if (
      !state ||
      typeof offsetMs !== 'number' ||
      !Number.isFinite(offsetMs) ||
      offsetMs < previousOffset
    )
      return
    changes.push({ ...state, offsetMs })
    previousOffset = offsetMs
  }
  return { ...initial, changes }
}

async function takeTelemetrySnapshot(): Promise<OneProfilerTelemetrySnapshot | null> {
  const value = await nativeCall()?.('profilerSnapshot', true)
  if (!isRecord(value) || typeof value.durationMs !== 'number') return null
  const deviceConditions = parseDeviceConditions(value.deviceConditions)
  return {
    executableUUID: str(value.executableUUID),
    route: str(value.route),
    startWallMs: num(value.startWallMs),
    durationMs: num(value.durationMs),
    ...(deviceConditions && { deviceConditions }),
    fps: num(value.fps),
    droppedFrames: num(value.droppedFrames),
    longestFrameMs: num(value.longestFrameMs),
    stalledTurns: num(value.stalledTurns),
    longestTurnMs: num(value.longestTurnMs),
    jsMs: num(value.jsMs),
    nativeMs: num(value.nativeMs),
    phases: parsePhases(value.phases),
    jsSamples: num(value.jsSamples),
    ...(parseJsTiers(value.jsTiers) ? { jsTiers: parseJsTiers(value.jsTiers) } : {}),
    reactCommits: num(value.reactCommits),
    topJsFunctions: parseTelemetryFunctions(value.topJsFunctions),
    ...(Array.isArray(value.topInterpretedJsFunctions)
      ? {
          topInterpretedJsFunctions: parseTelemetryFunctions(
            value.topInterpretedJsFunctions,
          ),
        }
      : {}),
    topReactComponents: parseReactComponents(value.topReactComponents),
    ...parseNativeSamples(value),
    ...parseStallFields(value),
    spans: parseSpans(value.spans),
    interaction: parseInteraction(value.interaction),
  }
}

function showOverlay(options?: OneProfilerOverlayOptions): boolean {
  const call = nativeCall()
  if (!call) return false
  return Boolean(
    options
      ? call('profilerOverlay', true, JSON.stringify(options))
      : call('profilerOverlay', true),
  )
}

function hideOverlay(): boolean {
  const call = nativeCall()
  if (!call) return false
  return Boolean(call('profilerOverlay', false))
}

function toggleOverlay(options?: OneProfilerOverlayOptions): boolean {
  const call = nativeCall()
  if (!call) return false
  const current = parseSnapshot(call('profilerSnapshot')).overlayVisible
  return Boolean(
    options
      ? call('profilerOverlay', !current, JSON.stringify(options))
      : call('profilerOverlay', !current),
  )
}

function Overlay({ enabled = true, position, expanded }: OneProfilerOverlayProps): null {
  useEffect(() => {
    if (!enabled) {
      hideOverlay()
      return
    }
    showOverlay({ position, expanded })
    return () => {
      hideOverlay()
    }
  }, [enabled, position, expanded])
  return null
}

export const Profiler: OneProfilerApi = Object.freeze({
  start,
  stop,
  isActive,
  snapshot,
  takeTelemetrySnapshot,
  showOverlay,
  hideOverlay,
  toggleOverlay,
  Overlay,
})
