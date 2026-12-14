// a simulator can start before the app loads any SDK facade, which would otherwise install this
import '../../../one-v3/src/platform/sdk/iosRuntime.ui.ios'
import {
  callSDK,
  observeSDK,
  type SDKHandle,
} from '../../../one-v3/src/platform/sdk/wire'
import type { LogEntry, NetworkEntry } from '../native/observability'

// simulators in a workspace window: each runs the Mac app binary headless in its own process
// (core-abi/macos/workspace/PeachSimulators.h). importing this links that native module.

export type SimulatorInspectorRow = {
  nodeId: number
  parentId: number | null
  type: string
  width: number
  height: number
  pressable?: boolean
  testID?: string
  text?: string
  label?: string
}

export type SimulatorInspectorBounds = {
  x: number
  y: number
  width: number
  height: number
}

export type SimulatorInspectorNode = {
  nodeId: number
  type: string
  testID?: string
  text?: string
  label?: string
  absolute?: SimulatorInspectorBounds
  layout?: SimulatorInspectorBounds
  computedStyle?: Record<string, string | number>
}

export type SimulatorState = {
  device: string
  deviceModel: string
  appName: string
  posture: string
  rest: string
  orientation: string
  dark: boolean
  hasPoses: boolean
  width: number
  height: number
  cornerRadii: readonly [number, number, number, number]
}

export type SimulatorStats = {
  commits: number
  frameTicks: number
  width: number
  height: number
  scale: number
  dark: boolean
  posture: string
  rest: string
  orientation: string
}

export type SimulatorEvent =
  | { type: 'ready'; width: number; height: number }
  | { type: 'size'; width: number; height: number }
  | { type: 'device'; name: string }
  | ({ type: 'state' } & SimulatorState)
  | { type: 'inspectTree'; revision: string; rows: readonly SimulatorInspectorRow[] }
  | { type: 'inspectNode'; node: SimulatorInspectorNode | null }
  | { type: 'inspectPick'; node: SimulatorInspectorNode | null }
  | ({ type: 'stats' } & SimulatorStats)
  /** the app's captured console, oldest first */
  | { type: 'logs'; entries: readonly LogEntry[] }
  /** the app's captured requests, oldest first */
  | { type: 'network'; entries: readonly NetworkEntry[] }
  /** a png of the screen, taken when the app first draws and each time the device leaves view */
  | { type: 'preview'; path: string }
  | { type: 'exited'; status: number }

export type SimulatorAppEntry = {
  id: string
  name: string
  path: string
  url?: string
  device: string
  deviceModel: string
  posture: string
  orientation: string
  hasPoses: boolean
  width: number
  height: number
  cornerRadii: readonly [number, number, number, number]
}

export type SimulatorOptions = {
  /** the Mac app bundle path, display name, or bundle id to run */
  app: string
  /** names the simulator's own home (state, settings, log) under the app's Application Support */
  profile: string
  /** a bundle or dev server to open instead of the app's own */
  url?: string
  /** CLI runtime home where the child writes app-runtime.json */
  runtimeHome?: string
  /** disable HMR in the child when requested by the CLI */
  noHmr?: boolean
}

export type WorkspaceOpenRequest = {
  requestId: number
  url?: string
  app?: string
  name?: string
  profile?: string
  device?: string
  posture?: string
  orientation?: string
  new?: boolean
  simId?: string
  runtimeHome?: string
  noHmr?: boolean
}

function isSimulatorAppEntry(value: unknown): value is SimulatorAppEntry {
  if (!value || typeof value !== 'object') return false
  const rec = value
  return (
    'id' in rec &&
    typeof rec.id === 'string' &&
    'name' in rec &&
    typeof rec.name === 'string' &&
    'path' in rec &&
    typeof rec.path === 'string' &&
    'device' in rec &&
    typeof rec.device === 'string' &&
    'deviceModel' in rec &&
    typeof rec.deviceModel === 'string' &&
    'posture' in rec &&
    typeof rec.posture === 'string' &&
    'orientation' in rec &&
    typeof rec.orientation === 'string' &&
    'hasPoses' in rec &&
    typeof rec.hasPoses === 'boolean' &&
    'width' in rec &&
    typeof rec.width === 'number' &&
    'height' in rec &&
    typeof rec.height === 'number' &&
    'cornerRadii' in rec &&
    Array.isArray(rec.cornerRadii)
  )
}

export function listSimulatorApps(): readonly SimulatorAppEntry[] {
  try {
    const raw = callSDK<unknown>('PeachSimulators', 7, undefined, [])
    return Array.isArray(raw) ? raw.filter(isSimulatorAppEntry) : []
  } catch {
    return []
  }
}

export function startSimulator({
  app,
  profile,
  url,
  runtimeHome,
  noHmr,
}: SimulatorOptions): number {
  return callSDK<number>('PeachSimulators', 0, undefined, [
    app,
    profile,
    url ?? '',
    runtimeHome ?? '',
    Boolean(noHmr),
  ])
}

export function simulatorPid(id: number): number {
  return callSDK<number>('PeachSimulators', 12, undefined, [id])
}

export function observeWorkspaceOpenRequests(
  listener: (request: WorkspaceOpenRequest) => void,
  failed: (error: Error) => void,
) {
  return observeSDK<WorkspaceOpenRequest>('PeachSimulators', 1, [], listener, failed)
}

export function replyWorkspaceOpenRequest(
  requestId: number,
  payload: Record<string, string | number | boolean>,
) {
  callSDK('PeachSimulators', 9, undefined, [requestId, payload])
}

export function getWorkspaceSingleWindowSetting(): boolean {
  try {
    return Boolean(callSDK<boolean>('PeachSimulators', 10, undefined, []))
  } catch {
    return false
  }
}

export function setWorkspaceSingleWindowSetting(enabled: boolean): boolean {
  try {
    return Boolean(callSDK<boolean>('PeachSimulators', 11, undefined, [enabled]))
  } catch {
    return false
  }
}

/** a device action by the menu's name: home, rotate-left, set-appearance... */
export function simulatorAction(
  id: number,
  name: string,
  payload?: string | number | boolean | Record<string, unknown>,
) {
  callSDK('PeachSimulators', 2, undefined, [id, name, payload ?? null])
}

export function requestSimulatorTree(id: number) {
  simulatorAction(id, 'inspect-tree')
}

export function requestSimulatorNode(id: number, nodeId: number) {
  simulatorAction(id, 'inspect-node', nodeId)
}

export function pickSimulatorNode(id: number, x: number, y: number) {
  simulatorAction(id, 'inspect-pick', { x, y })
}

export function requestSimulatorStats(id: number) {
  simulatorAction(id, 'inspect-stats')
}

/** what the app's devtools keep: its console and its requests */
export type SimulatorObservations = 'logs' | 'network'

export function requestSimulatorObservations(id: number, store: SimulatorObservations) {
  simulatorAction(id, `inspect-${store}`)
}

export function clearSimulatorObservations(id: number, store: SimulatorObservations) {
  simulatorAction(id, `clear-${store}`)
}

/** the child quits once its channel closes */
export function stopSimulator(id: number) {
  callSDK('PeachSimulators', 3, undefined, [id])
}

export function observeSimulator(
  id: number,
  listener: (event: SimulatorEvent) => void,
  failed: (error: Error) => void,
) {
  return observeSDK<SimulatorEvent>('PeachSimulators', 0, [id], listener, failed)
}

export type SimulatorNSView = SDKHandle & { readonly $type: { 'c:objc(cs)NSView': true } }

/**
 * a new NSView of the device for macOS.AppKitView, one per mount. it fits the device into its
 * bounds (capping at 1:1 unless allowUpscale is true), and the child draws only while a view shows.
 */
export function simulatorView(id: number, allowUpscale = false): SimulatorNSView {
  return callSDK<SimulatorNSView>('PeachSimulators', 1, undefined, [id, allowUpscale])
}

export function prepareSimulatorPopout(
  id: number,
  windowId: string,
  targetWidth: number,
  targetHeight: number,
  padLeft: number,
  padTop: number,
  padRight: number,
  padBottom: number,
) {
  callSDK('PeachSimulators', 4, undefined, [
    id,
    windowId,
    targetWidth,
    targetHeight,
    padLeft,
    padTop,
    padRight,
    padBottom,
  ])
}

export function dockSimulatorPopout(
  id: number,
  windowId: string,
  padLeft: number,
  padTop: number,
  padRight: number,
  padBottom: number,
) {
  callSDK('PeachSimulators', 5, undefined, [
    id,
    windowId,
    padLeft,
    padTop,
    padRight,
    padBottom,
  ])
}

export function setPopoutAspectLock(
  windowId: string,
  ratio: number,
  extraWidth: number,
  extraHeight: number,
) {
  callSDK('PeachSimulators', 6, undefined, [windowId, ratio, extraWidth, extraHeight])
}

export type SimulatorFoldMode = 'flat' | 'book' | 'laptop'

export function setSimulatorThreeD(
  id: number,
  active: boolean,
  rotX: number,
  rotY: number,
  scale: number,
  foldMode: SimulatorFoldMode,
) {
  callSDK('PeachSimulators', 8, undefined, [id, active, rotX, rotY, scale, foldMode])
}
