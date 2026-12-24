import type { NativeDevHost, NativeRuntime } from './types'

export const webSsrCssPath = '/@id/__x00__virtual:ssr-css.css'

declare global {
  interface Window {
    __oneRefetchLoader?: (href: string) => Promise<void>
  }
}

export function installPeachDevHost(
  reload: () => void,
  evaluateChunk?: (code: string) => Promise<void>,
) {
  let disconnectHot: (() => void) | undefined
  function disconnect() {
    disconnectHot?.()
    disconnectHot = undefined
  }
  globalThis.__oneNativeHost = {
    reload: () => {
      disconnect()
      reload()
    },
    error: (message) => console.error(message),
    ...(evaluateChunk ? { evaluateChunk } : {}),
    onConnect: (close) => {
      disconnect()
      disconnectHot = close
    },
  }
  return disconnect
}

let reconnectDelay = 250

export function connectNativeDevServer(
  url: string,
  runtime: NativeRuntime,
  host: NativeDevHost,
  platform: 'native' | 'web' = 'native',
) {
  const revision = runtime.revision()
  const configuredURL = new URL(url, platform === 'web' ? location.href : undefined)
  const bundleURL = host.bundleURL ? new URL(host.bundleURL) : undefined
  const socketURL =
    bundleURL && bundleURL.protocol !== 'file:'
      ? new URL(configuredURL.pathname + configuredURL.search, bundleURL)
      : configuredURL
  const app = bundleURL?.searchParams.get('app')
  if (app) socketURL.searchParams.set('app', app)
  if (socketURL.protocol === 'http:') socketURL.protocol = 'ws:'
  if (socketURL.protocol === 'https:') socketURL.protocol = 'wss:'
  socketURL.searchParams.set('epoch', revision.epoch)
  socketURL.searchParams.set('sequence', String(revision.sequence))
  const socket = new WebSocket(socketURL.href)
  const emitHot = (event: string, data?: unknown) =>
    window.dispatchEvent(new CustomEvent('__one:hot', { detail: { event, data } }))
  const pendingHot: string[] = []
  const sendHot = (event: Event) => {
    if (!(event instanceof CustomEvent)) return
    const detail: unknown = event.detail
    if (
      typeof detail !== 'object' ||
      detail === null ||
      !('event' in detail) ||
      typeof detail.event !== 'string' ||
      !('data' in detail)
    )
      return
    const message = JSON.stringify({
      type: 'devtools-event',
      event: detail.event,
      data: detail.data,
    })
    if (socket.readyState === WebSocket.CONNECTING) pendingHot.push(message)
    else if (socket.readyState === WebSocket.OPEN) socket.send(message)
  }
  if (platform === 'web') window.addEventListener('__one:hot-send', sendHot)
  let opened = false
  socket.onopen = () => {
    opened = true
    reconnectDelay = 250
    host.connectConsole?.(socket)
    for (const message of pendingHot) socket.send(message)
    pendingHot.length = 0
  }
  let refreshing: ReturnType<typeof setTimeout> | undefined
  let compileFailed = false
  socket.onmessage = (event) => {
    try {
      const message: unknown = JSON.parse(String(event.data))
      if (typeof message !== 'object' || message === null || !('type' in message)) {
        throw new Error(`invalid ${platform} HMR message`)
      }
      clearTimeout(refreshing)
      host.status?.()
      // most rebuilds land within a frame or two; only a slow one earns the status
      if (message.type === 'building') {
        refreshing = setTimeout(() => host.status?.('Refreshing…'), 300)
        return
      }
      if (message.type === 'reload') {
        host.reload()
      } else if (
        platform === 'web' &&
        message.type === 'devtools-event' &&
        'event' in message &&
        typeof message.event === 'string' &&
        'data' in message
      ) {
        emitHot(message.event, message.data)
      } else if (
        platform === 'web' &&
        message.type === 'loader-update' &&
        'refetch' in message &&
        Array.isArray(message.refetch) &&
        message.refetch.every((pattern) => typeof pattern === 'string') &&
        'reload' in message &&
        Array.isArray(message.reload) &&
        message.reload.every((pattern) => typeof pattern === 'string')
      ) {
        const path = window.location.pathname
        if (message.reload.some((pattern) => new RegExp(pattern).test(path))) {
          host.reload()
        } else if (message.refetch.some((pattern) => new RegExp(pattern).test(path))) {
          const refetchLoader = window.__oneRefetchLoader
          if (refetchLoader) {
            void refetchLoader(`${path}${window.location.search}`).catch(
              (error: unknown) => {
                host.error(error instanceof Error ? error.message : String(error))
              },
            )
          } else {
            host.reload()
          }
        }
      } else if (
        message.type === 'error' &&
        'message' in message &&
        typeof message.message === 'string'
      ) {
        compileFailed = true
        host.error(message.message)
      } else if (
        message.type === 'update' &&
        'code' in message &&
        typeof message.code === 'string'
      ) {
        if (platform === 'web') {
          emitHot('vite:beforeUpdate')
          for (const link of document.querySelectorAll(`link[href="${webSsrCssPath}"]`))
            link.remove()
        }
        const result: unknown = (0, eval)(message.code)
        if (typeof result !== 'object' || result === null || !('type' in result)) {
          throw new Error(`invalid ${platform} HMR result`)
        }
        if (result.type === 'reload') host.reload()
        else {
          if (compileFailed) host.clearError?.()
          compileFailed = false
          if (platform === 'web') emitHot('vite:afterUpdate')
        }
      } else {
        throw new Error(`invalid ${platform} HMR payload`)
      }
    } catch (error) {
      host.error(error instanceof Error ? error.message : String(error))
      host.reload()
    }
  }
  let reconnect: ReturnType<typeof setTimeout> | undefined
  socket.onclose = () => {
    clearTimeout(refreshing)
    if (platform === 'web') window.removeEventListener('__one:hot-send', sendHot)
    if (opened) host.error(`${platform} development connection closed; reconnecting`)
    // the server answers a socket from a stale revision with a reload
    reconnect = setTimeout(
      () => connectNativeDevServer(url, runtime, host, platform),
      reconnectDelay,
    )
    reconnectDelay = Math.min(reconnectDelay * 2, 4000)
  }
  host.onConnect?.(() => {
    clearTimeout(reconnect)
    socket.onclose = null
    socket.onmessage = null
    socket.close()
  })
  return socket
}
