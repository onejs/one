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

export function updateDesktopMetrics(
  width: number,
  height: number,
  scale: number,
  dark: boolean,
) {
  if (
    peachDevice.width === width &&
    peachDevice.height === height &&
    peachDevice.scale === scale &&
    peachDevice.dark === dark
  )
    return
  if (peachDevice.dark !== dark)
    emitDesktopEvent('appearanceChanged', { colorScheme: dark ? 'dark' : 'light' })
  if (globalThis.peachDeviceMetricsChanged)
    globalThis.peachDeviceMetricsChanged(desktopMetrics(width, height, scale, dark))
  else Object.assign(peachDevice, { width, height, scale, dark })
}

export function desktopDevice(
  width: number,
  height: number,
  scale: number,
  dark: boolean,
): PeachDevice {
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

export function desktopMetrics(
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
    const { width, height } = await new Bun.Image(
      await (headers ? read(url, headers) : loadImage(url).bytes),
    ).metadata()
    return { width, height }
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
