import { Database } from 'bun:sqlite'
import { existsSync, mkdirSync } from 'node:fs'
import { mkdir, mkdtemp } from 'node:fs/promises'
import { homedir, release } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { handleHigh, handleLow } from '@one/runtime/core/web/handle'
import { LinuxGPUCanvas } from './gpu-canvas'
import type {
  DesktopDeclaration,
  WindowAppearance,
  WindowLevel,
  WindowMode,
  WindowSize,
  WindowState,
} from '../../../one-v3/src/desktop/definitions'
import type { LinuxDesktopEvent } from '../../../one-v3/src/desktop/linuxEventTypes'
import type { OpenRequest } from '../../../one-v3/src/desktop/runtime'
import type { NativeCoreOperate, NativeResult } from '@one/runtime/core/ios/native-core'
import type {} from '@one/runtime/linux/desktop-events'
import type {} from '@one/runtime/linux/root'
import type { DeviceMetrics } from '@one/runtime/native/style-viewport'
import type {} from '@one/runtime/react-native/gesture-handler'
import type { PeachDevice } from '@one/runtime/web/coreContract'

type WindowChanged = (
  id: string,
  state: WindowState,
  width: number,
  height: number,
  scale: number,
  dark: boolean,
) => void
type TextEventName =
  | 'focus'
  | 'blur'
  | 'endEditing'
  | 'change'
  | 'selectionChange'
  | 'submitEditing'
  | 'keyPress'

type HostEvent =
  | [
      node: string,
      name: 'virtualView',
      value: Parameters<typeof globalThis.peachVirtualViewEvent>[1],
    ]
  | [
      recognizer: string,
      name: 'gesturePointer',
      value: {
        phase: Parameters<typeof globalThis.peachGesturePointer>[1]
        points: Parameters<typeof globalThis.peachGesturePointer>[2]
        contentTouch: boolean
      },
    ]
  | [node: string, name: TextEventName, value: Record<string, unknown>, window: string]
  | [node: string, name: 'switchChange', value: boolean]
  | [node: string, name: 'iframeLoad', value?: undefined]
  | [node: string, name: 'webView', value: [event: string, payload: string]]
  | [node: string, name: 'linuxCommand', id: string]
  | [
      id: string,
      name: 'linuxWindowCloseRequested' | 'linuxWindowReopen',
      value?: undefined,
    ]
  | [
      node: string,
      name: 'containerPresentation',
      value: { revision: number; eventCount: number; isPresented: false },
    ]
  | LinuxDesktopEvent

type LinuxAddon = {
  start(
    id: string,
    title: string,
    windowChanged: WindowChanged,
    resource: (id: number, url: string) => void,
    event: (...event: HostEvent) => boolean | void,
  ): boolean
  hostCall: (...args: unknown[]) => unknown
  operate<K extends string>(
    id: string,
    ...args: Parameters<NativeCoreOperate>
  ): NativeResult<K>
  value: (...args: unknown[]) => unknown
  commit(id: string, words: Uint32Array, bytes: Uint8Array): Uint32Array
  attachRoot(id: string, dispatch: (() => void) | undefined): void
  requestFrame(id?: string): void
  headlessFrame(x?: number, y?: number, value?: string): false | Promise<boolean>
  headlessSnapshot(): unknown
  setColorScheme(scheme: WindowAppearance): void
  desktopWindow(op: 'configure', stay: number): void
  desktopWindow(
    op: 'open',
    id: string,
    title: string,
    width: number,
    height: number,
    minWidth: number,
    minHeight: number,
    resizable: number,
    // 0 frameless, 1 standard, 2 content, 3 unified
    titleBar: number,
    owner: string,
    modal: number,
    mode: WindowMode,
  ): WindowState | undefined
  desktopWindow(op: 'focus', id: string): boolean
  desktopWindow(op: 'mode', id: string, mode: WindowMode): WindowState | undefined
  desktopWindow(
    op: 'size',
    id: string,
    width: number,
    height: number,
  ): WindowState | undefined
  desktopWindow(op: 'title' | 'subtitle', id: string, value: string): void
  desktopWindow(op: 'appearance', id: string, value: WindowAppearance): void
  desktopWindow(op: 'level', id: string, parent: string): void
  desktopWindow(op: 'close', id: string): void
  desktopWindow(op: 'destroy', id: string): Promise<boolean> | undefined
  resourceReady(id: number, bytes: Uint8Array): void
  openLink(href: string): Promise<void>
  sendNotification(id: string, title: string, body: string): Promise<void>
  withdrawNotification(id: string): Promise<void>
  promptAttachmentPath(): Promise<string>
  desktopPasswords(...args: unknown[]): Promise<string[] | boolean>
  readClipboard(): Promise<string>
  writeClipboard(...args: unknown[]): boolean
  pickDocuments(...args: unknown[]): Promise<{ uri: string; name: string }[] | null>
  setColorScheme(scheme: string): void
  imageSize(bytes: Uint8Array): [width: number, height: number]
  close(): void
  gi(namespace: string, version: string, name: string): unknown
}

const [appId, title] = process.argv.slice(2)
if (!appId || !/^[a-zA-Z][\w-]*(?:\.[a-zA-Z][\w-]*)+$/.test(appId) || !title)
  throw new Error('usage: one-linux-host <app-id> <window-title>')
const base = dirname(process.execPath)
const native: LinuxAddon = require(join(base, 'peach-linux.node'))
const bindingsPath = join(base, 'webgpu', 'index.js')
if (existsSync(bindingsPath)) {
  const bindings: { create(options: string[]): GPU; globals: object } = require(
    bindingsPath,
  )
  Object.assign(globalThis, bindings.globals)
  const gpu = bindings.create(['backend=vulkan'])
  Object.defineProperty(navigator, 'gpu', { configurable: true, value: gpu })
}
globalThis.peachLinuxGPUCanvas = (node, canvas) =>
  navigator.gpu ? new LinuxGPUCanvas(canvas, node, native.hostCall) : null
globalThis.peachLinuxResetGPUCanvas = (context) => {
  if (context instanceof LinuxGPUCanvas) context.reset()
}
const app = new URL('./app.js', pathToFileURL(process.execPath))
const dataDir = join(process.env.XDG_DATA_HOME ?? join(homedir(), '.local/share'), appId)
mkdirSync(dataDir, { recursive: true })
process.env.LIMESYNC_LOCAL_DIR ??= dataDir
const storage = new Database(join(dataDir, 'storage.sqlite'))
storage.run(
  'create table if not exists storage (key text primary key, value text not null)',
)
storage.run(`
  create table if not exists desktop_window_state (
    id text primary key,
    width integer not null check (width > 0),
    height integer not null check (height > 0),
    mode text not null check (mode in ('normal', 'maximized', 'fullscreen'))
  )
`)
type SavedWindow = {
  width: number
  height: number
  mode: Exclude<WindowMode, 'minimized'>
}
const restoredWindow = storage.query<SavedWindow, [string]>(
  'select width, height, mode from desktop_window_state where id = ?',
)
const saveWindow = storage.query<unknown, [string, number, number, WindowMode]>(`
  insert into desktop_window_state (id, width, height, mode) values (?, ?, ?, ?)
  on conflict (id) do update set width = excluded.width, height = excluded.height, mode = excluded.mode
`)
const storedValue = storage.query<{ value: string }, [string]>(
  'select value from storage where key = ?',
)
const storedKey = storage.query<{ key: string }, [number]>(
  'select key from storage order by rowid limit 1 offset ?',
)
const storageSize = storage.query<{ count: number }, []>(
  'select count(*) as count from storage',
)
const setStoredValue = storage.query(
  'insert into storage (key, value) values (?, ?) on conflict (key) do update set value = excluded.value',
)
const removeStoredValue = storage.query('delete from storage where key = ?')
const settingsKey = 'ReactNative.Settings'
const settings: Record<string, unknown> = JSON.parse(
  storedValue.get(settingsKey)?.value ?? '{}',
)
const imageCache = new Map<string, Uint8Array>()
const cacheLimit = 16 * 1024 * 1024
let imageCacheBytes = 0
let metrics:
  | { width: number; height: number; scale: number; dark: boolean; active: boolean }
  | undefined
let appFailure: unknown
const commandSnapshots = new Map<string, string>()
const desktopWindows = new Map<
  string,
  {
    request: OpenRequest
    state: WindowState
    root?: ReturnType<typeof globalThis.peachMountLinuxWindow>
    viewport?: PeachDevice
    saved?: SavedWindow
    restoringMode?: WindowMode
    changes: Set<() => void>
  }
>()
let desktop: DesktopDeclaration | undefined

function close() {
  const dispose = globalThis.peachDisposeLinuxRoot
  globalThis.peachDisposeLinuxRoot = undefined
  try {
    dispose?.()
    for (const { root } of desktopWindows.values()) root?.close()
    desktopWindows.clear()
  } finally {
    native.close()
  }
}

async function destroyWindow(id: string) {
  const entry = desktopWindows.get(id)
  if (!entry) return
  for (const [child, { request }] of desktopWindows) {
    if (request.owner === id) await destroyWindow(child)
  }
  const root = entry.root
  entry.root = undefined
  root?.close()
  await native.desktopWindow('destroy', id)
  desktopWindows.delete(id)
  commandSnapshots.delete(id)
  globalThis.peachDesktopClosed(id)
}

function linuxDesktopCall(
  ...request:
    | [op: 'configure', declaration: DesktopDeclaration]
    | [op: 'open', window: OpenRequest]
    | [op: 'focus' | 'close', id: string]
    | [op: 'title' | 'subtitle', id: string, value: string]
    | [op: 'size', id: string, size: WindowSize]
    | [op: 'mode', id: string, mode: WindowMode]
    | [op: 'appearance', id: string, appearance: WindowAppearance]
    | [op: 'level', id: string, level: WindowLevel]
    | [op: 'finishClose', id: string, allowed: boolean]
    | [op: 'quit']
    | [op: 'finishQuit', allowed: boolean]
    | [op: 'colorScheme', scheme: WindowAppearance]
) {
  switch (request[0]) {
    case 'configure':
      desktop = request[1]
      native.desktopWindow('configure', Number(desktop.lastWindowClosed === 'stay'))
      return
    case 'open': {
      const window = request[1]
      const options = desktop?.windows[window.kind]
      if (!options) return null
      const saved: SavedWindow | undefined = options.restore
        ? (restoredWindow.get(window.id) ?? {
            width: options.size[0],
            height: options.size[1],
            mode: 'normal',
          })
        : undefined
      const [width, height] = saved ? [saved.width, saved.height] : options.size
      const parent =
        window.owner ??
        (options.level === 'floating' && window.id !== 'main' ? 'main' : '')
      const state = native.desktopWindow(
        'open',
        window.id,
        options.title ?? title,
        width,
        height,
        ...(options.minSize ?? [0, 0]),
        Number(options.resizable !== false),
        options.titleBar === 'none'
          ? 0
          : !options.titleBar || options.titleBar === 'standard'
            ? 1
            : options.titleBar === 'content'
              ? 2
              : 3,
        parent,
        Number(window.presentation === 'sheet'),
        saved?.mode ?? 'normal',
      )
      if (!state) return null
      const route =
        window.id === 'main' && process.env.ONE_LINUX_HEADLESS_SOCKET
          ? (process.env.ONE_TEST_PATH ?? window.route)
          : window.route
      desktopWindows.set(window.id, {
        request: { ...window, route },
        state,
        saved,
        restoringMode: saved?.mode === 'normal' ? undefined : saved?.mode,
        changes: new Set(),
      })
      return state
    }
    case 'focus':
      return native.desktopWindow('focus', request[1])
    case 'close':
      native.desktopWindow('close', request[1])
      return
    case 'title':
    case 'subtitle':
      native.desktopWindow(...request)
      return
    case 'colorScheme':
      native.setColorScheme(request[1])
      return
    case 'appearance':
      native.desktopWindow('appearance', request[1], request[2])
      return
    case 'level': {
      const [, id, level] = request
      const window = desktopWindows.get(id)
      if (window)
        native.desktopWindow(
          'level',
          id,
          window.request.owner ?? (level === 'floating' && id !== 'main' ? 'main' : ''),
        )
      return
    }
    case 'size':
      return native.desktopWindow('size', request[1], ...request[2])?.size ?? request[2]
    case 'mode': {
      const window = desktopWindows.get(request[1])
      if (window) window.restoringMode = undefined
      return native.desktopWindow(...request)?.mode ?? null
    }
    case 'finishClose':
      if (request[2])
        void destroyWindow(request[1]).catch(globalThis.peachLinuxStartupFailed)
      return
    case 'quit':
      globalThis.peachDesktopQuitRequested()
      return
    case 'finishQuit':
      if (request[1]) close()
      return
  }
}

function deviceMetrics(): DeviceMetrics {
  if (!metrics) throw new Error('window size is unavailable')
  const { width, height, scale, dark } = metrics
  return {
    window: { width, height, scale },
    screen: { width, height, scale },
    fontScale: 1,
    contentSizeCategory: 0,
    isIPhoneX_deprecated: false,
    dark,
    safeArea: { top: 0, right: 0, bottom: 0, left: 0 },
    cornerRadii: [0, 0, 0, 0],
  }
}

function emit(name: string, value: unknown) {
  globalThis.__peachCallJSModule?.('RCTDeviceEventEmitter', 'emit', [name, value])
}

function colorScheme() {
  return metrics?.dark ? 'dark' : 'light'
}

function appState() {
  if (desktop)
    return Array.from(desktopWindows.values()).some(({ state }) => state.focused)
      ? 'active'
      : 'background'
  return metrics?.active ? 'active' : 'background'
}

Object.assign(globalThis, {
  __DEV__: false,
  localStorage: {
    get length() {
      return storageSize.get()?.count ?? 0
    },
    key: (index: number) => (index < 0 ? null : (storedKey.get(index)?.key ?? null)),
    getItem: (key: string) => storedValue.get(String(key))?.value ?? null,
    setItem: (key: string, value: string) => {
      setStoredValue.run(String(key), String(value))
    },
    removeItem: (key: string) => {
      removeStoredValue.run(String(key))
    },
    clear: () => {
      storage.run('delete from storage')
    },
  },
  nativeModuleProxy: {
    DevSettings: {},
    ExceptionsManager: {
      reportException({ isFatal, message }: { isFatal: boolean; message: string }) {
        const error = new Error(message)
        if (isFatal) globalThis.peachLinuxStartupFailed(error)
        else console.error(error)
      },
    },
    ImageLoader: {
      getConstants: () => ({}),
      getSize: async (url: string) => native.imageSize(await loadBytes(url)),
      getSizeWithHeaders: getImageDimensions,
      async prefetchImage(url: string) {
        if (imageCache.has(url)) return true
        const bytes = await loadBytes(url)
        if (!imageCache.has(url) && bytes.length <= cacheLimit) {
          for (const [key, cached] of imageCache) {
            if (imageCacheBytes + bytes.length <= cacheLimit) break
            imageCache.delete(key)
            imageCacheBytes -= cached.length
          }
          imageCache.set(url, bytes)
          imageCacheBytes += bytes.length
        }
        return true
      },
      async queryCache(urls: string[]) {
        return Object.fromEntries(
          urls.filter((url) => imageCache.has(url)).map((url) => [url, 'memory']),
        )
      },
    },
    SettingsManager: {
      getConstants: () => ({ settings: { ...settings } }),
      setValues(values: Record<string, unknown>) {
        Object.assign(settings, values)
        setStoredValue.run(settingsKey, JSON.stringify(settings))
      },
      deleteValues(keys: string[]) {
        for (const key of keys) delete settings[key]
        setStoredValue.run(settingsKey, JSON.stringify(settings))
      },
    },
    Appearance: {
      getColorScheme: colorScheme,
      setColorScheme: (scheme: string) => native.setColorScheme(scheme),
      addListener() {},
      removeListeners() {},
    },
    AppState: {
      getConstants: () => ({ initialAppState: appState() }),
      getCurrentAppState: (receive: (state: { app_state: string }) => void) =>
        receive({ app_state: appState() }),
      addListener() {},
      removeListeners() {},
    },
    LinkingManager: {
      openURL: (href: string) => native.openLink(href),
      getInitialURL: async () => null,
      addListener() {},
      removeListeners() {},
    },
  },
  peachOpenLinuxLink: (href: string) => native.openLink(href),
  peachLinuxStartupFailed(error: unknown) {
    appFailure = error
    close()
  },
  __peachDesktop: linuxDesktopCall,
  __peachValue: native.value,
  __peachCommit: (...args: unknown[]) =>
    args[0] instanceof Uint32Array && args[1] instanceof Uint8Array
      ? native.commit('main', args[0], args[1])
      : Reflect.apply(native.operate, native, ['main', ...args]),
  __peachCall(op: string, ...args: unknown[]) {
    switch (op) {
      case 'measure': {
        const [node, callback] = args
        if (typeof callback === 'function')
          queueMicrotask(() => callback(native.hostCall('uiMeasure', node)))
        return
      }
      case 'uiMeasure':
      case 'uiMeasureLayout':
      case 'gestureResponder':
      case 'gestureCurrentResponder':
      case 'gestureClearResponder':
      case 'gestureSwitchSize':
      case 'gestureRemoveSwitch':
      case 'clearPresentation':
      case 'animateScroll':
      case 'scrollTo':
      case 'scrollToEnd':
      case 'listItemFrame':
      case 'virtualView':
      case 'layerShader':
      case 'layerShaderUniforms':
      case 'skinRipple':
      case 'linuxInputOrigin':
      case 'linuxMenu':
      case 'linuxDropTarget':
      case 'linuxTerminalConfigure':
      case 'linuxTerminalFeed':
      case 'linuxIFrameRelease':
      case 'webView':
      case 'webViewCommand':
      case 'webViewRelease':
      case 'linuxAudio':
      case 'normalizeBarColor':
      case 'markdown':
      case 'markdownTask':
      case 'markdownRelease':
      case 'markdownPrefetch':
        return native.hostCall(op, ...args)
      case 'imagePrefetch':
        return
      case 'commandRole':
        if (desktop && args[0] === 'quit') {
          if (args[1]) globalThis.peachDesktopQuitRequested()
          return true
        }
        if (desktop && args[0] === 'settings') {
          const available = Object.values(desktop.windows).some(
            (window) => window.role === 'settings',
          )
          if (available && args[1]) globalThis.peachDesktopShowSettings()
          return available
        }
        return native.hostCall(op, ...args)
      case 'commandsChanged': {
        if (desktopWindows.size) {
          for (const [id, { request }] of desktopWindows)
            applyCommands(
              id,
              globalThis.peachReadCommands?.(id, request.kind),
              Number(args[0]),
            )
        } else if (!desktop) {
          applyCommands('main', JSON.parse(String(args[1])), Number(args[0]))
        }
        return
      }
      case 'gestureSwitch':
      case 'activityIndicator':
      case 'textInput':
        return native.hostCall(op, args[0], JSON.parse(String(args[1])))
      case 'textInputCommand':
        return native.hostCall(op, args[0], args[1], JSON.parse(String(args[2])))
      case 'container':
        return native.hostCall(op, ...args)
      case 'sendLinuxNotification':
        return native.sendNotification(String(args[0]), String(args[1]), String(args[2]))
      case 'withdrawLinuxNotification':
        return native.withdrawNotification(String(args[0]))
      case 'linuxPromptAttachmentPath':
        return native.promptAttachmentPath()
      case 'linuxDesktopPasswords':
        return native.desktopPasswords(...args)
      case 'readLinuxClipboard':
        return native.readClipboard()
      case 'writeLinuxClipboard':
        return native.writeClipboard(...args)
      case 'pickLinuxDocuments':
        return pickDocuments(...args)
      case 'getImageSize': {
        const source = String(args[0])
        const url = source.startsWith('/') ? pathToFileURL(source).href : source
        return getImageDimensions(url)
      }
      case 'now':
        return Number(process.hrtime.bigint()) / 1e6
      case 'assetURL':
        return 'data:application/octet-stream;base64,' + args[1]
      case 'decodeUtf8':
        return args[0] instanceof Uint8Array ? new TextDecoder().decode(args[0]) : ''
      case 'appState':
        return appState()
      case 'platformConstants':
        return {
          interfaceIdiom: 'unknown',
          osVersion: release(),
          systemName: 'Linux',
          isTesting: false,
        }
      case 'bundleURL':
        return app.href
      case 'deviceMetrics':
        return deviceMetrics()
      case 'requestFrame':
        return native.requestFrame()
      default:
        throw new Error(`unknown Linux host operation: ${op}`)
    }
  },
  peachLinuxAttachRoot: native.attachRoot,
  __oneGI: native.gi,
})

function applyCommands(id: string, state: unknown, structure: number) {
  if (!state) return
  const snapshot = JSON.stringify(state)
  const previous = commandSnapshots.get(id)
  if (previous === snapshot) return
  commandSnapshots.set(id, snapshot)
  native.hostCall('commandsChanged', state, previous === undefined ? 1 : structure, id)
}

const windowChanged: WindowChanged = (id, state, width, height, scale, dark) => {
  const previousAppState = appState()
  const entry = desktopWindows.get(id)
  const previous = metrics
  if (id === 'main') {
    metrics = { width, height, scale, dark, active: state.focused }
    if (!previous) {
      globalThis.peachDevice = {
        personality: 0,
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
      void import(fileURLToPath(app)).catch(globalThis.peachLinuxStartupFailed)
      return
    }
    if (previous.dark !== dark) emit('appearanceChanged', { colorScheme: colorScheme() })
    if (
      previous.width !== width ||
      previous.height !== height ||
      previous.scale !== scale ||
      previous.dark !== dark
    ) {
      globalThis.peachDeviceMetricsChanged?.(deviceMetrics())
    }
  }
  if (entry) {
    const previous = entry.saved
    const { mode, visible, size } = state
    if (
      previous &&
      visible &&
      mode !== 'minimized' &&
      (!entry.restoringMode || entry.restoringMode === mode)
    ) {
      entry.restoringMode = undefined
      const [width, height] = mode === 'normal' ? size : [previous.width, previous.height]
      if (
        width > 0 &&
        height > 0 &&
        (mode !== previous.mode || width !== previous.width || height !== previous.height)
      ) {
        saveWindow.run(id, width, height, mode)
        entry.saved = { width, height, mode }
      }
    }
    entry.state = state
    globalThis.peachDesktopUpdate(id, state)
  }
  const nextAppState = appState()
  if (previousAppState !== nextAppState)
    emit('appStateDidChange', { app_state: nextAppState })
  if (entry) {
    const viewport = entry.viewport
    if (!viewport) {
      const device: PeachDevice = {
        personality: 0,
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
      entry.viewport = device
      entry.root = globalThis.peachMountLinuxWindow(id, entry.request.route, device, {
        call: globalThis.__peachCall,
        commit: (words, bytes) => native.commit(id, words, bytes),
        operate: <K extends string>(...args: Parameters<NativeCoreOperate>) =>
          native.operate<K>(id, ...args),
        requestFrame: () => native.requestFrame(id),
        styleViewport: () => device,
        observeStyleViewport(change) {
          entry.changes.add(change)
          return () => void entry.changes.delete(change)
        },
      })
      applyCommands(id, globalThis.peachReadCommands?.(id, entry.request.kind), 1)
    } else if (
      viewport.width !== width ||
      viewport.height !== height ||
      viewport.scale !== scale ||
      viewport.dark !== dark
    ) {
      Object.assign(viewport, { width, height, scale, dark })
      for (const change of entry.changes) change()
    }
    entry.root?.focus(state.focused)
  }
}

async function loadBytes(url: string, headers?: Record<string, string>) {
  const cached = headers ? undefined : imageCache.get(url)
  if (cached) return cached
  const resolved = new URL(url, app)
  if (resolved.protocol === 'file:') return Bun.file(fileURLToPath(resolved)).bytes()
  const response = await fetch(resolved, { headers })
  if (!response.ok) throw new Error('asset request failed (' + response.status + ')')
  return response.bytes()
}

async function getImageDimensions(url: string, headers?: Record<string, string>) {
  const [width, height] = native.imageSize(await loadBytes(url, headers))
  return { width, height }
}

async function pickDocuments(...args: unknown[]) {
  const files = await native.pickDocuments(...args)
  if (!files) return { canceled: true, assets: null }
  const cache = join(
    process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'),
    appId,
    'documents',
  )
  await mkdir(cache, { recursive: true })
  const assets = await Promise.all(
    files.map(async ({ uri, name }) => {
      const directory = await mkdtemp(join(cache, 'pick-'))
      const path = join(directory, name)
      const source = Bun.file(new URL(uri))
      const size = await Bun.write(path, source)
      return { uri: pathToFileURL(path).href, name, mimeType: source.type, size }
    }),
  )
  return { canceled: false, assets }
}

function loadResource(id: number, url: string) {
  void loadBytes(url).then(
    (data) => native.resourceReady(id, data),
    () => native.resourceReady(id, new Uint8Array()),
  )
}

function hostEvent(...event: HostEvent) {
  const [node, name, value] = event
  if (name === 'gesturePointer') {
    globalThis.peachGesturePointer?.(node, value.phase, value.points, value.contentTouch)
    return
  }
  if (name === 'containerPresentation') {
    const id = Number(node)
    return globalThis.peachContainerEvent(
      handleLow(id),
      handleHigh(id),
      value.eventCount ? 'presentedChange' : 'shouldDismiss',
      JSON.stringify(value),
    )
  }
  queueMicrotask(() => {
    if (name === 'virtualView') {
      globalThis.peachVirtualViewEvent?.(node, value)
    } else if (name === 'switchChange') {
      globalThis.peachSwitchChange?.(node, value)
    } else if (name === 'iframeLoad') {
      const id = Number(node)
      globalThis.peachContainerEvent(handleLow(id), handleHigh(id), 'load', '{}')
    } else if (name === 'webView') {
      globalThis.peachWebViewEvent?.(node, value[0], value[1])
    } else if (name === 'linuxCommand') {
      globalThis.peachRunCommand?.(value, node)
    } else if (name === 'linuxWindowCloseRequested') {
      globalThis.peachDesktopCloseRequested(node)
    } else if (name === 'linuxWindowReopen') {
      globalThis.peachDesktopReopen()
    } else if (
      name === 'terminalInput' ||
      name === 'terminalViewport' ||
      name === 'linuxMenuSelected' ||
      name === 'linuxFilesDropped'
    ) {
      emit(name, { node, value })
      globalThis.peachLinuxDesktopEvent?.(...event)
    } else {
      globalThis.peachTextInputEvent?.(node, name, JSON.stringify(value))
      if (
        name === 'focus' ||
        name === 'blur' ||
        name === 'change' ||
        name === 'selectionChange'
      ) {
        const window = event[3]
        const kind = desktopWindows.get(window)?.request.kind
        applyCommands(window, globalThis.peachReadCommands?.(window, kind), 0)
      }
    }
  })
}

const headlessSocket = process.env.ONE_LINUX_HEADLESS_SOCKET
const headlessControl =
  headlessSocket &&
  Bun.serve({
    unix: headlessSocket,
    async fetch(request) {
      const { pathname } = new URL(request.url)
      if (pathname === '/ready' && request.method === 'GET')
        return new Response(null, { status: (await native.headlessFrame()) ? 204 : 503 })
      if (pathname === '/accessibility' && request.method === 'GET')
        return Response.json(native.headlessSnapshot())
      if ((pathname !== '/tap' && pathname !== '/fill') || request.method !== 'POST')
        return new Response(null, { status: 404 })
      const coordinates: unknown = await request.json().catch(() => null)
      const fill = pathname === '/fill'
      if (!Array.isArray(coordinates) || coordinates.length !== (fill ? 3 : 2))
        return new Response(null, { status: 400 })
      const [x, y, value] = coordinates
      if (
        typeof x !== 'number' ||
        typeof y !== 'number' ||
        !Number.isFinite(x) ||
        !Number.isFinite(y) ||
        (fill && (typeof value !== 'string' || value.includes('\0')))
      )
        return new Response(null, { status: 400 })
      const painted = fill
        ? await native.headlessFrame(x, y, value)
        : await native.headlessFrame(x, y)
      if (!painted) return new Response(null, { status: 409 })
      return new Response(null, { status: 204 })
    },
  })

function finish() {
  try {
    if (appFailure !== undefined) throw appFailure
  } finally {
    close()
    if (headlessControl) headlessControl.stop(true)
    storage.close()
  }
}

Object.assign(globalThis, { peachLinuxFinish: finish })
try {
  native.start(appId, title, windowChanged, loadResource, hostEvent)
  const appearance = headlessSocket && process.env.ONE_TEST_APPEARANCE
  if (appearance === 'dark' || appearance === 'light') native.setColorScheme(appearance)
} catch (error) {
  finish()
  throw error
}
