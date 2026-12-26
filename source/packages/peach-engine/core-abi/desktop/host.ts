import { Database } from 'bun:sqlite'
import { release } from 'node:os'
import { isAbsolute, join } from 'node:path'
import { installDOMStorage } from '@one/runtime/core/web/dom-storage'
import { Personality, type PeachDevice } from '@one/runtime/web/coreContract'
import type { PlatformConstants } from '@one/runtime/native/hostCallContract'
import type { DeviceMetrics } from '@one/runtime/native/style-viewport'

export function emitDesktopEvent(name: string, value: unknown) {
  globalThis.__peachCallJSModule?.('RCTDeviceEventEmitter', 'emit', [name, value])
}

export type DesktopMetrics = DeviceMetrics['window'] &
  Required<Pick<DeviceMetrics, 'dark' | 'reducedMotion' | 'highContrast'>>

export function updateDesktopMetrics(next: DesktopMetrics) {
  if (peachDevice.dark !== next.dark)
    emitDesktopEvent('appearanceChanged', { colorScheme: next.dark ? 'dark' : 'light' })
  if (globalThis.peachDeviceMetricsChanged)
    globalThis.peachDeviceMetricsChanged(desktopMetrics(next))
  else Object.assign(peachDevice, next)
}

export function desktopDevice({
  width,
  height,
  scale,
  dark,
}: DesktopMetrics): PeachDevice {
  return {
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
}

export function desktopMetrics({
  width,
  height,
  scale,
  dark,
  reducedMotion,
  highContrast,
}: DesktopMetrics): DeviceMetrics {
  const window = { width, height, scale }
  return {
    window,
    screen: window,
    dark,
    reducedMotion,
    highContrast,
    fontScale: 1,
    safeArea: { top: 0, right: 0, bottom: 0, left: 0 },
    cornerRadii: [0, 0, 0, 0],
    contentSizeCategory: 0,
    isIPhoneX_deprecated: false,
  }
}

declare global {
  function __peachValue(
    op: 'svgImageSize',
    bytes: Uint8Array,
  ): [number, number] | undefined
}

export function createDesktopHost(host: {
  systemName: 'Linux' | 'Windows'
  bundleURL: string
  call(op: string, ...args: unknown[]): unknown
  appState(): string
  deviceMetrics(): DeviceMetrics
  resourceReady(id: number, bytes: Uint8Array): void
}) {
  const requests = new AbortController()
  const cache = new Map<string, Uint8Array>()
  const loading = new Map<
    string,
    { bytes: Promise<Uint8Array>; users: number; cancel(): void }
  >()
  const pending = new Map<number, (() => void) | undefined>()
  const cacheLimit = 16 * 1024 * 1024
  const cacheBytes = (url: string, bytes: Uint8Array) =>
    128 + url.length * 2 + bytes.byteLength
  let size = 0

  async function read(
    url: string,
    headers?: Record<string, string>,
    signal = requests.signal,
  ) {
    if (isAbsolute(url)) return Bun.file(url).bytes()
    const resolved = new URL(url, host.bundleURL || undefined)
    if (resolved.protocol === 'file:') return Bun.file(resolved).bytes()
    const response = await fetch(resolved, { headers, signal })
    if (!response.ok) throw new Error('asset request failed (' + response.status + ')')
    return response.bytes()
  }

  function loadImage(url: string) {
    const cached = cache.get(url)
    if (cached) return { bytes: Promise.resolve(cached), cancel: undefined }
    const current = loading.get(url)
    if (current) {
      current.users++
      return current
    }
    const controller = new AbortController()
    const signal = AbortSignal.any([requests.signal, controller.signal])
    const request = {
      users: 1,
      bytes: read(url, undefined, signal).finally(() => {
        if (loading.get(url) === request) loading.delete(url)
      }),
      cancel() {
        if (--request.users === 0 && loading.get(url) === request) {
          loading.delete(url)
          controller.abort()
        }
      },
    }
    loading.set(url, request)
    return request
  }

  async function getImageSize(url: string, headers?: Record<string, string>) {
    const bytes = await (headers ? read(url, headers) : loadImage(url).bytes)
    try {
      const { width, height } = await new Bun.Image(bytes).metadata()
      return { width, height }
    } catch (error) {
      const size = __peachValue('svgImageSize', bytes)
      if (!size) throw error
      return { width: size[0], height: size[1] }
    }
  }

  async function prefetchImage(url: string) {
    const bytes = await loadImage(url).bytes
    const cost = cacheBytes(url, bytes)
    if (!cache.has(url) && cost <= cacheLimit && !requests.signal.aborted) {
      for (const [key, cached] of cache) {
        if (size + cost <= cacheLimit) break
        cache.delete(key)
        size -= cacheBytes(key, cached)
      }
      cache.set(url, bytes)
      size += cost
    }
    return true
  }

  function call(op: string, ...args: unknown[]) {
    switch (op) {
      case 'getImageSize':
        return getImageSize(String(args[0]))
      case 'imagePrefetch': {
        const urls = Array.isArray(args[0]) ? args[0] : [args[0]]
        for (const url of urls.slice(0, 64))
          if (typeof url === 'string') void prefetchImage(url).catch(() => false)
        return
      }
      case 'measure': {
        const [node, callback] = args
        if (typeof callback === 'function')
          queueMicrotask(() => callback(host.call('uiMeasure', node)))
        return
      }
      case 'now':
        return Number(process.hrtime.bigint()) / 1e6
      case 'assetURL':
        return args.length === 1
          ? new URL('one-native-assets/' + args[0], host.bundleURL).href
          : 'data:application/octet-stream;base64,' + args[1]
      case 'appState':
        return host.appState()
      case 'platformConstants': {
        const locale = new Intl.Locale(new Intl.DateTimeFormat().resolvedOptions().locale)
        return {
          interfaceIdiom: 'unknown',
          osVersion: release(),
          systemName: host.systemName,
          isTesting: false,
          isRTL: locale.getTextInfo().direction === 'rtl',
          isMacCatalyst: false,
          forceTouchAvailable: false,
        } satisfies PlatformConstants
      }
      case 'bundleURL':
        return host.bundleURL
      case 'deviceMetrics':
        return host.deviceMetrics()
      default:
        return host.call(op, ...args)
    }
  }

  return {
    call,
    AppState: {
      getConstants: () => ({ initialAppState: host.appState() }),
      getCurrentAppState: (receive: (state: { app_state: string }) => void) =>
        receive({ app_state: host.appState() }),
      addListener() {},
      removeListeners() {},
    },
    getImageSize,
    prefetchImage,
    async queryCache(urls: string[]) {
      return Object.fromEntries(
        urls.filter((url) => cache.has(url)).map((url) => [url, 'memory']),
      )
    },
    loadResource(id: number, url: string) {
      // core urls are nonempty. the hosts send an empty url on last release.
      if (!url) {
        pending.get(id)?.()
        pending.delete(id)
        return
      }
      const request = loadImage(url)
      pending.set(id, request.cancel)
      void request.bytes
        .catch(() => new Uint8Array())
        .then((bytes) => {
          if (pending.delete(id)) host.resourceReady(id, bytes)
        })
    },
    close() {
      pending.clear()
      requests.abort()
      cache.clear()
    },
  }
}

export function createDesktopNativeModuleProxy(
  host: ReturnType<typeof createDesktopHost>,
  {
    colorScheme,
    setColorScheme,
    openURL,
    reportFatal,
  }: {
    colorScheme(): 'dark' | 'light'
    setColorScheme(scheme: string): void
    openURL(url: string): Promise<void>
    reportFatal(error: Error): void
  },
) {
  const settingsKey = 'ReactNative.Settings'
  let settings: Record<string, unknown> | undefined
  const readSettings = () => {
    if (!settings) {
      const stored =
        typeof localStorage !== 'undefined' ? localStorage.getItem(settingsKey) : null
      settings = stored ? JSON.parse(stored) : {}
    }
    return settings!
  }
  const persistSettings = (current: Record<string, unknown>) => {
    if (typeof localStorage !== 'undefined')
      localStorage.setItem(settingsKey, JSON.stringify(current))
  }
  return {
    DevSettings: {},
    ExceptionsManager: {
      reportException({ isFatal, message }: { isFatal: boolean; message: string }) {
        const error = new Error(message)
        if (isFatal) reportFatal(error)
        else console.error(error)
      },
    },
    ImageLoader: {
      getConstants: () => ({}),
      async getSize(url: string) {
        const { width, height } = await host.getImageSize(url)
        return [width, height]
      },
      getSizeWithHeaders: host.getImageSize,
      prefetchImage: host.prefetchImage,
      queryCache: host.queryCache,
    },
    SettingsManager: {
      getConstants: () => ({ settings: { ...readSettings() } }),
      setValues(values: Record<string, unknown>) {
        const current = readSettings()
        Object.assign(current, values)
        persistSettings(current)
      },
      deleteValues(keys: string[]) {
        const current = readSettings()
        for (const key of keys) delete current[key]
        persistSettings(current)
      },
    },
    Appearance: {
      getColorScheme: colorScheme,
      setColorScheme,
      addListener() {},
      removeListeners() {},
    },
    AppState: host.AppState,
    LinkingManager: {
      openURL,
      getInitialURL: async () => null,
      addListener() {},
      removeListeners() {},
    },
  }
}

export function openDesktopStorage(directory: string) {
  const database = new Database(join(directory, 'storage.sqlite'))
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
  return database
}
