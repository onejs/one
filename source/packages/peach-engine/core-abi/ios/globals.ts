import { installBackgroundWorkers } from '../native/background-workers'
import type { NativeConsoleLevel } from '@one/native-engine/types'

declare global {
  function __peachCall(op: 'exception', reason: unknown): void
  // the DOM globals install these when a root starts
  var __oneReportError: ((error: unknown) => boolean) | undefined
  var __oneReportRejection:
    | ((promise: Promise<unknown>, reason: unknown) => boolean)
    | undefined
}

const call = globalThis.__peachCall
const {
  Event: HostEvent,
  MessageEvent: HostMessageEvent,
  ErrorEvent: HostErrorEvent,
  CloseEvent: HostCloseEvent,
} = globalThis
type SocketEvent =
  | { type: 'open'; protocol: string }
  | { type: 'message'; data: string | ArrayBuffer }
  | { type: 'error'; message: string }
  | { type: 'close'; code: number; reason: string }
type SocketHandler<T extends Event> = ((this: DevWebSocket, event: T) => void) | null
type WebSocketOptions = {
  headers?: Record<string, string>
  protocols?: string | string[]
}
const sockets = new Map<number, DevWebSocket>()

class DevWebSocket extends EventTarget {
  static CONNECTING = 0
  static OPEN = 1
  static CLOSING = 2
  static CLOSED = 3
  readonly CONNECTING = DevWebSocket.CONNECTING
  readonly OPEN = DevWebSocket.OPEN
  readonly CLOSING = DevWebSocket.CLOSING
  readonly CLOSED = DevWebSocket.CLOSED
  readonly id: number
  private negotiatedProtocol = ''
  readyState = DevWebSocket.CONNECTING
  onopen: SocketHandler<Event> = null
  binaryType: BinaryType = 'blob'
  onmessage: SocketHandler<MessageEvent<string | ArrayBuffer | Blob>> = null
  onerror: SocketHandler<ErrorEvent> = null
  onclose: SocketHandler<CloseEvent> = null
  readonly url: string
  constructor(url: string | URL, options: string | string[] | WebSocketOptions = []) {
    super()
    this.url = String(url)
    const { protocols = [], headers }: WebSocketOptions =
      typeof options === 'string' || Array.isArray(options)
        ? { protocols: options }
        : options
    const offered = typeof protocols === 'string' ? [protocols] : [...protocols]
    if (
      offered.some(
        (protocol) =>
          typeof protocol !== 'string' ||
          !/^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/.test(protocol),
      ) ||
      new Set(offered).size !== offered.length
    ) {
      throw new DOMException('Invalid WebSocket subprotocols', 'SyntaxError')
    }
    this.id = call(
      'socketOpen',
      this.url,
      JSON.stringify({
        protocols: offered,
        headers: Object.fromEntries(new Headers(headers)),
      }),
    )
    sockets.set(this.id, this)
  }
  get protocol() {
    return this.negotiatedProtocol
  }
  send(message: string | ArrayBuffer | ArrayBufferView | Blob) {
    if (this.readyState === DevWebSocket.CONNECTING)
      throw new DOMException('The WebSocket is still connecting', 'InvalidStateError')
    if (this.readyState !== DevWebSocket.OPEN) return
    if (message instanceof Blob) {
      // keep the frame in order with synchronous sends that follow it.
      const bytes = Bun.peek(message.arrayBuffer())
      if (!(bytes instanceof ArrayBuffer))
        throw new TypeError('Expected an in-memory Blob')
      message = bytes
    }
    const payload =
      typeof message === 'string' || message instanceof Uint8Array
        ? message
        : ArrayBuffer.isView(message)
          ? new Uint8Array(message.buffer, message.byteOffset, message.byteLength)
          : new Uint8Array(message)
    call('socketSend', this.id, payload)
  }
  close(code = 1000, reason = '') {
    if (!Number.isInteger(code) || (code !== 1000 && (code < 3000 || code > 4999)))
      throw new Error('invalid WebSocket close code')
    if (this.readyState >= DevWebSocket.CLOSING) return
    this.readyState = DevWebSocket.CLOSING
    call('socketClose', this.id, code, reason)
  }
  receive(event: SocketEvent) {
    switch (event.type) {
      case 'open':
        this.negotiatedProtocol = event.protocol
        this.readyState = DevWebSocket.OPEN
        return this.notify(this.onopen, new HostEvent('open'))
      case 'message':
        return this.notify(
          this.onmessage,
          new HostMessageEvent('message', {
            data:
              typeof event.data === 'string' || this.binaryType === 'arraybuffer'
                ? event.data
                : new Blob([event.data]),
          }),
        )
      case 'error':
        return this.notify(
          this.onerror,
          new HostErrorEvent('error', { message: event.message }),
        )
      case 'close':
        this.readyState = DevWebSocket.CLOSED
        sockets.delete(this.id)
        return this.notify(
          this.onclose,
          new HostCloseEvent('close', { code: event.code, reason: event.reason }),
        )
    }
  }

  private notify<T extends Event>(handler: SocketHandler<T>, event: T) {
    this.dispatchEvent(event)
    handler?.call(this, event)
  }
}

// app code may replace Promise (react native installs its library on jsc); microtasks keep the intrinsic one
const resolved = Promise.resolve()
const immediates = new Map<number, () => void>()
let nextImmediate = 0
let drainQueued = false
const consoleLevels: NativeConsoleLevel[] = ['log', 'info', 'warn', 'error', 'debug']
let consoleSocket: WebSocket | undefined
const pendingConsole: string[] = []
const bundleURL = call('bundleURL')
const diagnosticsEnabled = call('diagnosticsEnabled')
const development = /^https?:\/\//.test(bundleURL)

function logToConsole(level: NativeConsoleLevel, args: unknown[]) {
  const message = args
    .map((value) =>
      value instanceof Error
        ? [String(value), value.stack].filter(Boolean).join('\n')
        : String(value),
    )
    .join(' ')
  call(level === 'error' ? 'error' : 'log', message)
  if (!development) return
  const payload = JSON.stringify({ type: 'console', level, message })
  if (consoleSocket?.readyState === DevWebSocket.OPEN) consoleSocket.send(payload)
  else {
    if (pendingConsole.length === 100) pendingConsole.shift()
    pendingConsole.push(payload)
  }
}

// as react native's JSTimers, immediates run before control returns to the host
function drainImmediates() {
  drainQueued = false
  try {
    for (const [id, run] of immediates) {
      immediates.delete(id)
      run()
    }
  } finally {
    if (immediates.size && !drainQueued) {
      drainQueued = true
      resolved.then(drainImmediates)
    }
  }
}

declare global {
  var peachSocketEvent: (id: number, event: SocketEvent) => void
}

installBackgroundWorkers(development)

if (diagnosticsEnabled) {
  Object.defineProperty(globalThis, '__oneV3InternalDiagnostics', {
    value: {
      mark: () => call('diagnosticsMark'),
      setMetadata: (metadata: Record<string, string>) =>
        call('diagnosticsMetadata', JSON.stringify(metadata)),
      setDestination: (url: string, headers: Record<string, string>) => {
        if (typeof headers === 'object' && headers)
          call('diagnosticsDestination', url, JSON.stringify(headers))
      },
    },
  })
}
globalThis.peachSocketEvent = (id, event) => sockets.get(id)?.receive(event)
Object.assign(globalThis, {
  global: globalThis,
  WebSocket: DevWebSocket,
  __oneNativeHost: {
    bundleURL,
    reload: () => call('reload'),
    error: (message: string) => call('error', message),
    status: (text?: string) => call('devStatus', text ?? ''),
    clearError: () => call('clearError'),
    connectConsole(socket: WebSocket) {
      consoleSocket = socket
      for (const payload of pendingConsole) socket.send(payload)
      pendingConsole.length = 0
    },
  },
  setImmediate: (callback: (...args: unknown[]) => void, ...args: unknown[]) => {
    const id = ++nextImmediate
    immediates.set(id, () => callback(...args))
    if (!drainQueued) {
      drainQueued = true
      resolved.then(drainImmediates)
    }
    return id
  },
  clearImmediate: (id: number) => immediates.delete(id),
  queueMicrotask: (callback: () => void) => {
    resolved.then(callback)
  },
  console: Object.fromEntries(
    consoleLevels.map((level) => [
      level,
      (...args: unknown[]) => logToConsole(level, args),
    ]),
  ),
})

// what a timer or microtask leaves uncaught reaches bun, not the host, which reports only what it calls
process.on('uncaughtException', (error) => {
  if (!globalThis.__oneReportError?.(error)) call('exception', error)
})
process.on('unhandledRejection', (reason, promise) => {
  if (!globalThis.__oneReportRejection?.(promise, reason)) call('exception', reason)
})
