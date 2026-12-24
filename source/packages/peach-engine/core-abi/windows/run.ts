import { Database } from 'bun:sqlite'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import { installDOMStorage } from '@one/runtime/core/web/dom-storage'
import { handleHigh, handleLow } from '@one/runtime/core/web/handle'
import { opCode } from '@one/runtime/core/web/op-code'
import { Personality } from '@one/runtime/web/coreContract'
import type { NativeCoreOperate, NativeResult } from '@one/runtime/core/ios/native-core'
import type { DeviceMetrics } from '@one/runtime/native/style-viewport'
import type { WindowsAppState } from '@one/runtime/windows/app-state'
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
  appState(): WindowsAppState
  close(): void
}

type CoreArgument =
  Parameters<NativeCoreOperate> extends [number, ...infer Args] ? Args[number] : never

function deviceMetrics(
  width: number,
  height: number,
  scale: number,
  dark: boolean,
): DeviceMetrics {
  const window = { width, height, scale }
  return {
    window,
    screen: window,
    dark,
    fontScale: 1,
    safeArea: { top: 0, right: 0, bottom: 0, left: 0 },
    cornerRadii: [0, 0, 0, 0],
    contentSizeCategory: 0,
    isIPhoneX_deprecated: false,
  }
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

globalThis.__peachCommit = commit
Object.assign(globalThis, {
  __peachValue: host.value,
  __peachDesktop: (op: string, ...args: unknown[]) => host.call(op, ...args),
  __peachCall(op: string, ...args: unknown[]) {
    if (op === 'deviceMetrics') return deviceMetrics(...host.metrics())
    if (op === 'assetURL') return 'data:application/octet-stream;base64,' + args[1]
    return host.call(op, ...args)
  },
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
let appState = host.appState()
const appStateListeners = new Set<(state: WindowsAppState) => void>()
globalThis.peachWindowsAppState = {
  current: () => appState,
  subscribe(listener) {
    appStateListeners.add(listener)
    return () => void appStateListeners.delete(listener)
  },
}
const resources = new AbortController()
host.onEvent((node, name, payload) => {
  if (name === 'resource') {
    void fetch(payload, { signal: resources.signal })
      .then((response) => (response.ok ? response.bytes() : new Uint8Array()))
      .catch(() => new Uint8Array())
      .then((bytes) => {
        if (!resources.signal.aborted) host.call('resourceData', Number(node), bytes)
      })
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
let storage: Database | undefined
try {
  const [width, height, scale, dark] = host.metrics()
  globalThis.peachDevice = {
    personality: Personality.none,
    width,
    height,
    scale,
    dark,
    safeTop: 0,
    safeRight: 0,
    safeBottom: 0,
    safeLeft: 0,
    cornerRadii: [0, 0, 0, 0],
  }
  if (appFile) {
    const windows = process.env.WINDIR
    if (!windows) throw new Error('the Windows system fonts directory is unavailable')
    const font = await Bun.file(join(windows, 'Fonts', 'segoeui.ttf')).bytes()
    host.operate(opCode('font'), font, '')
    const local = process.env.LOCALAPPDATA
    if (!local) throw new Error('the Windows local app data directory is unavailable')
    const data = join(local, 'One', createHash('sha256').update(appFile).digest('hex'))
    mkdirSync(data, { recursive: true })
    const database = (storage = new Database(join(data, 'storage.sqlite')))
    database.run(
      'create table if not exists storage (key text primary key, value text not null)',
    )
    const length = database.query<{ count: number }, []>(
      'select count(*) as count from storage',
    )
    const key = database.query<{ key: string }, [number]>(
      'select key from storage order by rowid limit 1 offset ?',
    )
    const get = database.query<{ value: string }, [string]>(
      'select value from storage where key = ?',
    )
    const set = database.query(
      'insert into storage (key, value) values (?, ?) on conflict (key) do update set value = excluded.value',
    )
    const remove = database.query('delete from storage where key = ?')
    installDOMStorage({
      length: () => length.get()?.count ?? 0,
      key: (index) => key.get(index)?.key ?? null,
      get: (name) => get.get(name)?.value ?? null,
      set: (name, value) => {
        set.run(name, value)
      },
      remove: (name) => {
        remove.run(name)
      },
      clear: () => {
        database.run('delete from storage')
      },
    })
    await import(pathToFileURL(appFile).href)
  }
} catch (error) {
  finish()
  throw error
}

function afterFrame(time: number) {
  if (startupFailed) throw startupError
  const nextState = host.appState()
  if (nextState !== appState) {
    appState = nextState
    for (const change of appStateListeners) change(nextState)
  }
  const [width, height, scale, dark] = host.metrics()
  if (
    width !== peachDevice.width ||
    height !== peachDevice.height ||
    scale !== peachDevice.scale ||
    dark !== peachDevice.dark
  ) {
    if (globalThis.peachDeviceMetricsChanged)
      globalThis.peachDeviceMetricsChanged(deviceMetrics(width, height, scale, dark))
    else Object.assign(peachDevice, { width, height, scale, dark })
  }
  if (host.value('takeChanged')) globalThis.peachSampleValues?.()
  globalThis.peachTick?.(time)
  if (host.value('takeChanged')) globalThis.peachSampleValues?.()
  const callbacks = [...frameCallbacks.values()]
  frameCallbacks.clear()
  for (const callback of callbacks) callback(time)
}

function finish() {
  resources.abort()
  globalThis.peachDisposeWindowsRoot?.()
  storage?.close()
  host.close()
}

Object.assign(globalThis, {
  peachWindowsAfterFrame: afterFrame,
  peachWindowsFinish: finish,
})
