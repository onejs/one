// a raw chrome devtools protocol client over one target's websocket: request
// and response by id, events by method, and flattened child sessions through
// `sessionId`. tools use it where playwright's own cdp session would attach to
// (and enable domains on) targets the measurement must leave alone.

export class CdpWs {
  private ws: WebSocket
  private nextId = 1
  private pending = new Map<
    number,
    {
      resolve: (v: any) => void
      reject: (e: any) => void
      timeout: ReturnType<typeof setTimeout>
    }
  >()
  private ready: Promise<void>
  private listeners = new Map<string, Array<(params: any, sessionId?: string) => void>>()
  constructor(url: string) {
    this.ws = new WebSocket(url)
    this.ready = new Promise((resolve, reject) => {
      this.ws.addEventListener('open', () => resolve())
      this.ws.addEventListener('error', () => reject(new Error(`ws error ${url}`)))
      this.ws.addEventListener('close', () => reject(new Error('CDP websocket closed')))
    })
    this.ws.addEventListener('close', () => this.rejectPending())
    this.ws.addEventListener('message', (ev) => {
      const data = typeof ev.data === 'string' ? ev.data : ''
      if (!data) return
      let msg: any
      try {
        msg = JSON.parse(data)
      } catch {
        return
      }
      if (msg.id && this.pending.has(msg.id)) {
        const p = this.pending.get(msg.id)!
        this.pending.delete(msg.id)
        clearTimeout(p.timeout)
        if (msg.error) p.reject(new Error(msg.error.message))
        else p.resolve(msg.result)
      } else if (msg.method) {
        for (const listener of this.listeners.get(msg.method) ?? [])
          listener(msg.params, msg.sessionId)
      }
    })
  }
  on<Params = any>(
    method: string,
    listener: (params: Params, sessionId?: string) => void,
  ) {
    this.listeners.set(method, [...(this.listeners.get(method) ?? []), listener])
  }
  off(method: string, listener: (params: any, sessionId?: string) => void) {
    this.listeners.set(
      method,
      (this.listeners.get(method) ?? []).filter((entry) => entry !== listener),
    )
  }
  async open() {
    await this.ready
  }
  send<Result = any>(
    method: string,
    params: unknown = {},
    timeoutMs = 30_000,
    sessionId?: string,
  ): Promise<Result> {
    if (this.ws.readyState !== WebSocket.OPEN)
      return Promise.reject(new Error('CDP websocket is not open'))
    const id = this.nextId++
    return new Promise((resolve, reject) => {
      const timeout = setTimeout(() => {
        if (this.pending.has(id)) {
          this.pending.delete(id)
          reject(new Error(`timeout ${method}`))
        }
      }, timeoutMs)
      this.pending.set(id, { resolve, reject, timeout })
      try {
        this.ws.send(JSON.stringify({ id, method, params, sessionId }))
      } catch (error) {
        this.pending.delete(id)
        clearTimeout(timeout)
        reject(error instanceof Error ? error : new Error(String(error)))
      }
    })
  }
  private rejectPending() {
    const error = new Error('CDP websocket closed')
    for (const request of this.pending.values()) {
      clearTimeout(request.timeout)
      request.reject(error)
    }
    this.pending.clear()
  }
  close() {
    this.rejectPending()
    try {
      this.ws.close()
    } catch {}
  }
}
