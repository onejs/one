// cold-path XMLHttpRequest built over Bun's native fetch + AbortController.
type Listener = (event: { type: string; target: DuoXMLHttpRequest }) => void

class DuoXMLHttpRequest {
  static readonly UNSENT = 0
  static readonly OPENED = 1
  static readonly HEADERS_RECEIVED = 2
  static readonly LOADING = 3
  static readonly DONE = 4

  readonly UNSENT = 0
  readonly OPENED = 1
  readonly HEADERS_RECEIVED = 2
  readonly LOADING = 3
  readonly DONE = 4

  readyState = 0
  status = 0
  statusText = ''
  responseURL = ''
  responseType: '' | 'text' | 'json' | 'arraybuffer' | 'blob' = ''
  response: unknown = ''
  responseText = ''
  timeout = 0
  withCredentials = false

  onreadystatechange: Listener | null = null
  onload: Listener | null = null
  onerror: Listener | null = null
  onabort: Listener | null = null
  ontimeout: Listener | null = null
  onloadend: Listener | null = null
  onprogress: Listener | null = null

  private method = 'GET'
  private url = ''
  private requestHeaders = new Headers()
  private responseHeaders = new Headers()
  private controller: AbortController | null = null
  private listeners = new Map<string, Set<Listener>>()

  addEventListener(type: string, listener: Listener): void {
    let set = this.listeners.get(type)
    if (!set) {
      set = new Set()
      this.listeners.set(type, set)
    }
    set.add(listener)
  }

  removeEventListener(type: string, listener: Listener): void {
    this.listeners.get(type)?.delete(listener)
  }

  private emit(type: string): void {
    const event = { type, target: this }
    const prop = Reflect.get(this, 'on' + type)
    if (typeof prop === 'function') prop.call(this, event)
    const set = this.listeners.get(type)
    if (set) {
      for (const listener of [...set]) listener.call(this, event)
    }
  }

  private setState(next: number): void {
    if (this.readyState === next) return
    this.readyState = next
    this.emit('readystatechange')
  }

  open(method: string, url: string | URL): void {
    this.method = method.toUpperCase()
    this.url = String(url)
    this.requestHeaders = new Headers()
    this.responseHeaders = new Headers()
    this.status = 0
    this.statusText = ''
    this.responseURL = ''
    this.response = ''
    this.responseText = ''
    this.setState(DuoXMLHttpRequest.OPENED)
  }

  setRequestHeader(name: string, value: string): void {
    this.requestHeaders.append(name, value)
  }

  overrideMimeType(_mime: string): void {}

  getResponseHeader(name: string): string | null {
    return this.responseHeaders.get(name)
  }

  getAllResponseHeaders(): string {
    const lines: string[] = []
    this.responseHeaders.forEach((value, key) => {
      lines.push(`${key.toLowerCase()}: ${value}`)
    })
    return lines.length ? lines.join('\r\n') + '\r\n' : ''
  }

  abort(): void {
    if (this.controller) {
      this.controller.abort('abort')
      this.controller = null
    }
  }

  send(body?: BodyInit | null): void {
    const controller = new AbortController()
    this.controller = controller
    let timer: ReturnType<typeof setTimeout> | null = null
    let timedOut = false
    if (this.timeout > 0) {
      timer = setTimeout(() => {
        timedOut = true
        controller.abort('timeout')
      }, this.timeout)
    }

    const requestBody =
      this.method === 'GET' || this.method === 'HEAD' ? undefined : (body ?? undefined)

    void fetch(this.url, {
      method: this.method,
      headers: this.requestHeaders,
      body: requestBody,
      credentials: this.withCredentials ? 'include' : 'same-origin',
      signal: controller.signal,
    })
      .then(async (res) => {
        this.status = res.status
        this.statusText = res.statusText
        this.responseURL = res.url
        this.responseHeaders = res.headers
        this.setState(DuoXMLHttpRequest.HEADERS_RECEIVED)
        this.setState(DuoXMLHttpRequest.LOADING)

        if (this.responseType === 'arraybuffer') {
          this.response = await res.arrayBuffer()
        } else if (this.responseType === 'blob') {
          this.response = await res.blob()
        } else {
          const text = await res.text()
          this.responseText = text
          if (this.responseType === 'json') {
            try {
              this.response = JSON.parse(text)
            } catch {
              this.response = null
            }
          } else {
            this.response = text
          }
        }
        this.emit('progress')
        this.setState(DuoXMLHttpRequest.DONE)
        this.emit('load')
        this.emit('loadend')
      })
      .catch(() => {
        this.setState(DuoXMLHttpRequest.DONE)
        if (timedOut) this.emit('timeout')
        else if (controller.signal.aborted) this.emit('abort')
        else this.emit('error')
        this.emit('loadend')
      })
      .finally(() => {
        if (timer !== null) clearTimeout(timer)
        if (this.controller === controller) this.controller = null
      })
  }
}

export function installXhrService(): void {
  if (!('XMLHttpRequest' in globalThis)) {
    Object.defineProperty(globalThis, 'XMLHttpRequest', {
      value: DuoXMLHttpRequest,
      configurable: true,
      writable: true,
    })
  }
}
