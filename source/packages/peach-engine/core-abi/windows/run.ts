import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import { handleHigh, handleLow } from '@one/runtime/core/web/handle'
import {
  desktopDevice,
  createDesktopHost,
  createDesktopNativeModuleProxy,
  desktopMetrics,
  type DesktopMetrics,
  emitDesktopEvent,
  openDesktopStorage,
  updateDesktopMetrics,
} from '../desktop/host'
import type {} from '@one/runtime/core/ios/native-core'
import type {} from '@one/runtime/ios/virtual-view-host'
import type {} from '@one/runtime/react-native/gesture-switch'
import type {} from '@one/runtime/windows/native-controls'
import type {} from '@one/runtime/windows/root'

type WindowsHost = {
  open(title: string, software: boolean): number
  operate: typeof __peachCommit
  value: typeof __peachValue
  call(op: string, ...args: unknown[]): unknown
  onEvent(callback: (node: string, name: string, payload: string) => void): void
  metrics(): DesktopMetrics
  appState(): string
  close(): void
}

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
  deviceMetrics: () => desktopMetrics(host.metrics()),
})
globalThis.__peachCommit = host.operate
Object.assign(globalThis, {
  __DEV__: false,
  nativeModuleProxy: createDesktopNativeModuleProxy(desktop, {
    colorScheme: () => (host.metrics().dark ? 'dark' : 'light'),
    setColorScheme(scheme) {
      host.call('colorScheme', scheme)
    },
    async openURL(url) {
      await host.call('openURL', url)
    },
    reportFatal(error) {
      globalThis.peachWindowsStartupFailed(error)
    },
  }),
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
    if (name === 'switchChange') {
      const parsed: unknown = JSON.parse(payload)
      if (
        parsed &&
        typeof parsed === 'object' &&
        'value' in parsed &&
        typeof parsed.value === 'boolean'
      )
        globalThis.peachSwitchChange?.(node, parsed.value)
      return
    }
    if (name === 'virtualView') {
      globalThis.peachVirtualViewEvent?.(node, JSON.parse(payload))
      return
    }
    globalThis.peachTextInputEvent?.(node, name, payload)
    globalThis.peachWindowsControlEvent?.(Number(node), name, payload)
    globalThis.peachWebViewEvent?.(node, name, payload)
  })
})
console.log(`One core ABI ${abi >>> 16}.${abi & 0xffff}, Bun ${Bun.version}`)
let storage: ReturnType<typeof openDesktopStorage> | undefined
const testURL = process.env.ONE_TEST_CONNECTION
try {
  if (testURL && process.env.ONE_TEST_APPEARANCE)
    host.call('colorScheme', process.env.ONE_TEST_APPEARANCE)
  globalThis.peachDevice = desktopDevice(host.metrics())
  if (appFile) {
    const local = process.env.LOCALAPPDATA
    if (!local) throw new Error('the Windows local app data directory is unavailable')
    const data = join(local, 'One', createHash('sha256').update(appFile).digest('hex'))
    mkdirSync(data, { recursive: true })
    storage = openDesktopStorage(data)
    await import(bundleURL)
    if (testURL) connectTest(testURL)
  }
} catch (error) {
  finish()
  throw error
}

function connectTest(url: string) {
  const socket = new WebSocket(url)
  socket.onclose = () => host.call('commandRole', 'close', 1)
  socket.onmessage = ({ data }) => {
    const { id, method, params } = JSON.parse(data)
    const reply = (result: unknown) => socket.send(JSON.stringify({ id, result }))
    try {
      if (method === 'snapshot') return reply(host.call('testSnapshot'))
      if (method === 'unsettled') return reply(host.call('testUnsettled'))
      if (
        method !== 'input' ||
        !Number.isFinite(params?.x) ||
        !Number.isFinite(params?.y)
      )
        throw new Error('Invalid Windows test request')
      const { x, y, value } = params
      if (value === undefined) host.call('testInput', x, y)
      else if (typeof value === 'string') host.call('testInput', x, y, value)
      else throw new Error('Expected a string for fill')
      requestAnimationFrame(() => reply(null))
    } catch (error) {
      socket.send(JSON.stringify({ id, error: String(error) }))
    }
  }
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
    updateDesktopMetrics(host.metrics())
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
