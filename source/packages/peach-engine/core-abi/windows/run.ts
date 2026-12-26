import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import { handleHigh, handleLow } from '@one/runtime/core/web/handle'
import { opCode } from '@one/runtime/core/web/op-code'
import {
  desktopDevice,
  createDesktopHost,
  desktopMetrics,
  emitDesktopEvent,
  openDesktopStorage,
  updateDesktopMetrics,
} from '../desktop/host'
import type { NativeCoreOperate, NativeResult } from '@one/runtime/core/ios/native-core'
import type {} from '@one/runtime/windows/native-controls'
import type {} from '@one/runtime/windows/root'

type WindowsHost = {
  open(title: string, software: boolean): number
  apply(commands: Uint32Array, payload: Uint8Array): Uint32Array
  operate: NativeCoreOperate
  value: typeof __peachValue
  call(op: string, ...args: unknown[]): unknown
  onEvent(callback: (node: string, name: string, payload: string) => void): void
  metrics(): [width: number, height: number, scale: number, dark: boolean]
  appState(): string
  close(): void
}

type CoreArgument =
  Parameters<NativeCoreOperate> extends [number, ...infer Args] ? Args[number] : never

const {
  positionals: [requestedTitle],
  values,
} = parseArgs({
  args: process.argv.slice(2),
  allowPositionals: true,
  options: { app: { type: 'string' }, software: { type: 'boolean' } },
})

const hostDirectory = dirname(process.execPath)
// a built app sits beside its host, so opening the executable opens it
const built = join(hostDirectory, 'app.js')
const appFile = values.app ? resolve(values.app) : existsSync(built) ? built : undefined
const bundleURL = appFile ? pathToFileURL(appFile).href : ''
const title =
  requestedTitle ??
  (appFile === built
    ? JSON.parse(readFileSync(join(hostDirectory, 'app.json'), 'utf8')).name
    : 'One')
process.env.MICROSOFT_WINDOWSAPPRUNTIME_BASE_DIRECTORY = hostDirectory
const host: WindowsHost = require(join(hostDirectory, 'peach-windows.node'))
function commit<K extends string>(op: number, ...args: CoreArgument[]): NativeResult<K>
function commit(commands: Uint32Array, payload: Uint8Array): Uint32Array
function commit(op: number | Uint32Array, ...args: CoreArgument[]) {
  if (typeof op === 'number') return host.operate(op, ...args)
  const [payload] = args
  if (!(payload instanceof Uint8Array)) throw new TypeError('expected a commit payload')
  return host.apply(op, payload)
}

let frameRequested = false
const desktop = createDesktopHost({
  systemName: 'Windows',
  bundleURL,
  call(op, ...args) {
    if (op !== 'requestFrame') return host.call(op, ...args)
    frameRequested = true
  },
  resourceReady: (id, bytes) => host.call('resourceData', id, bytes),
  appState: host.appState,
  deviceMetrics: () => desktopMetrics(...host.metrics()),
})
globalThis.__peachCommit = commit
Object.assign(globalThis, {
  nativeModuleProxy: { AppState: desktop.AppState },
  __peachValue: host.value,
  __peachDesktop: (op: string, ...args: unknown[]) => host.call(op, ...args),
  __peachCall: desktop.call,
})
let startupError: unknown
let startupFailed = false
globalThis.peachWindowsStartupFailed = (error) => {
  startupFailed = true
  startupError = error
}
const frameCallbacks = new Map<number, FrameRequestCallback>()
let frameId = 0
globalThis.requestAnimationFrame = (callback) => {
  frameCallbacks.set(++frameId, callback)
  return frameId
}
globalThis.cancelAnimationFrame = (id) => {
  if (id != null) frameCallbacks.delete(id)
}

const abi = host.open(title, values.software === true)
let pendingState: string | undefined
let metricsChanged = false
host.onEvent((node, name, payload) => {
  if (name === 'frame') {
    frameRequested = true
    return
  }
  if (name === 'appState') {
    pendingState = payload
    return
  }
  if (name === 'deviceMetrics') {
    metricsChanged = true
    return
  }
  if (name === 'resource') {
    desktop.loadResource(Number(node), payload)
    return
  }
  queueMicrotask(() => {
    if (name === 'iframeLoad') {
      const id = Number(node)
      globalThis.peachContainerEvent(handleLow(id), handleHigh(id), 'load', '{}')
      return
    }
    globalThis.peachTextInputEvent?.(node, name, payload)
    globalThis.peachWindowsControlEvent?.(Number(node), name, payload)
    globalThis.peachWebViewEvent?.(node, name, payload)
  })
})
console.log(`One core ABI ${abi >>> 16}.${abi & 0xffff}, Bun ${Bun.version}`)
let storage: ReturnType<typeof openDesktopStorage> | undefined
try {
  globalThis.peachDevice = desktopDevice(...host.metrics())
  if (appFile) {
    const windows = process.env.WINDIR
    if (!windows) throw new Error('the Windows system fonts directory is unavailable')
    const font = await Bun.file(join(windows, 'Fonts', 'segoeui.ttf')).bytes()
    host.operate(opCode('font'), font, '')
    const local = process.env.LOCALAPPDATA
    if (!local) throw new Error('the Windows local app data directory is unavailable')
    const data = join(local, 'One', createHash('sha256').update(appFile).digest('hex'))
    mkdirSync(data, { recursive: true })
    storage = openDesktopStorage(data)
    await import(bundleURL)
  }
} catch (error) {
  finish()
  throw error
}

function afterFrame(time: number) {
  if (startupFailed) throw startupError
  if (!frameRequested && !pendingState && !metricsChanged && !frameCallbacks.size) return
  frameRequested = false
  if (pendingState) {
    const state = pendingState
    pendingState = undefined
    emitDesktopEvent('appStateDidChange', { app_state: state })
  }
  if (metricsChanged) {
    metricsChanged = false
    updateDesktopMetrics(...host.metrics())
  }
  if (host.value('takeChanged')) globalThis.peachSampleValues?.()
  if (frameCallbacks.size) {
    // like PeachHostLoop, allow cancellation during a frame and defer new requests.
    const readyThrough = frameId
    for (const [id, callback] of frameCallbacks) {
      if (id > readyThrough) break
      frameCallbacks.delete(id)
      callback(time)
    }
  }
  globalThis.peachTick?.(time)
  if (host.value('takeChanged')) globalThis.peachSampleValues?.()
}

function finish() {
  desktop.close()
  globalThis.peachDisposeWindowsRoot?.()
  storage?.close()
  host.close()
}

Object.assign(globalThis, {
  peachWindowsAfterFrame: afterFrame,
  peachWindowsFinish: finish,
})
