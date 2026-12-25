// cold-path Web Notification API bridged to macOS UserNotifications (pd/native/notifications.mm).
declare function __peachCall(op: string, ...args: unknown[]): unknown

export interface DuoNotificationOptions {
  body?: string
  tag?: string
  silent?: boolean
  data?: unknown
}

class DuoNotification {
  readonly title: string
  readonly body: string
  readonly tag: string
  readonly silent: boolean
  readonly data: unknown
  private readonly id: string | null

  onclick: ((event: { type: string; target: DuoNotification }) => void) | null = null
  onclose: ((event: { type: string; target: DuoNotification }) => void) | null = null
  onerror: ((event: { type: string; target: DuoNotification }) => void) | null = null
  onshow: ((event: { type: string; target: DuoNotification }) => void) | null = null

  static get permission(): NotificationPermission {
    const raw = __peachCall('notificationPermission')
    if (raw === 'granted' || raw === 'denied') return raw
    return 'default'
  }

  static async requestPermission(
    callback?: (permission: NotificationPermission) => void,
  ): Promise<NotificationPermission> {
    const raw = await new Promise((resolve) =>
      __peachCall('notificationRequest', resolve),
    )
    const state: NotificationPermission =
      raw === 'granted' || raw === 'denied' ? raw : 'default'
    callback?.(state)
    return state
  }

  constructor(title: string, options: DuoNotificationOptions = {}) {
    this.title = String(title)
    this.body = options.body ?? ''
    this.tag = options.tag ?? ''
    this.silent = Boolean(options.silent)
    this.data = options.data ?? null
    const id = __peachCall(
      'notificationShow',
      this.title,
      JSON.stringify({
        body: this.body,
        tag: this.tag,
        silent: this.silent,
      }),
    )
    this.id = typeof id === 'string' && id.length > 0 ? id : null
    queueMicrotask(() => {
      if (this.id) this.onshow?.({ type: 'show', target: this })
      else this.onerror?.({ type: 'error', target: this })
    })
  }

  close(): void {
    if (!this.id) return
    __peachCall('notificationClose', this.id)
    this.onclose?.({ type: 'close', target: this })
  }
}

export function installNotificationService(): void {
  if (!('Notification' in globalThis)) {
    Object.defineProperty(globalThis, 'Notification', {
      value: DuoNotification,
      configurable: true,
      writable: true,
    })
  }
}
