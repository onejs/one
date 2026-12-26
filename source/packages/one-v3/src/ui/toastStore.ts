import {
  TOAST_LIMIT,
  TOAST_TIMEOUT,
  type ToastAddOptions,
  type ToastCloseReason,
  type ToastManager,
  type ToastManagerEvent,
  type ToastObject,
  type ToastPromiseOptions,
  type ToastUpdateOptions,
} from './toastTypes'

// Base UI's toast store, shared by web and iOS: the newest toast first, each
// closing itself after its timeout unless it is loading, every timer paused
// while the toasts are hovered or focused or the window is not, and the toasts
// past the limit marked rather than dropped. a closed toast stays as `ending`
// until its part reports the exit finished.

type State = {
  toasts: ToastObject[]
  hovering: boolean
  focused: boolean
  windowFocused: boolean
}

type Timer = {
  timeout: ReturnType<typeof setTimeout> | undefined
  start: number
  remaining: number
}

let counter = 0
function nextId() {
  counter += 1
  return `toast-${counter}`
}

function markLimited(toasts: ToastObject[], limit: number) {
  let active = 0
  return toasts.map((toast) => {
    if (toast.transitionStatus === 'ending') return toast
    const limited = active >= limit
    active += 1
    return toast.limited === limited ? toast : { ...toast, limited }
  })
}

function stage<Value>(
  option: string | ToastUpdateOptions | ((value: Value) => string | ToastUpdateOptions),
  value: Value,
): ToastUpdateOptions {
  const resolved = typeof option === 'function' ? option(value) : option
  return typeof resolved === 'string' ? { title: resolved } : resolved
}

export class ToastStore {
  state: State = { toasts: [], hovering: false, focused: false, windowFocused: true }
  private listeners = new Set<() => void>()
  private timers = new Map<string, Timer>()
  private pressed = new Set<string>()
  private paused = false

  constructor(
    private timeout = TOAST_TIMEOUT,
    private limit = TOAST_LIMIT,
  ) {}

  subscribe = (listener: () => void) => {
    this.listeners.add(listener)
    return () => {
      this.listeners.delete(listener)
    }
  }

  get expanded() {
    return this.state.hovering || this.state.focused
  }

  private get holding() {
    return this.expanded || !this.state.windowFocused || this.pressed.size > 0
  }

  private set(next: Partial<State>) {
    this.state = { ...this.state, ...next }
    for (const listener of this.listeners) listener()
  }

  private setToasts(toasts: ToastObject[]) {
    const settled = !toasts.some((toast) => toast.transitionStatus !== 'ending')
    // the interaction ends with the last toast
    this.set(settled ? { toasts, hovering: false, focused: false } : { toasts })
    if (settled && !this.holding) this.resume()
  }

  configure(timeout: number, limit: number) {
    this.timeout = timeout
    if (limit === this.limit) return
    this.limit = limit
    this.setToasts(markLimited(this.state.toasts, limit))
  }

  find(id: string) {
    return this.state.toasts.find((toast) => toast.id === id)
  }

  add = (options: ToastAddOptions): string => {
    const id = options.id ?? nextId()
    const existing = this.find(id)
    if (existing && existing.transitionStatus !== 'ending') {
      // adding an id that is showing updates it and restarts its timer
      this.change(id, options, true)
      return id
    }
    const others = this.state.toasts.filter((toast) => toast.id !== id)
    const toast: ToastObject = {
      ...options,
      id,
      updateKey: 0,
      transitionStatus: 'starting',
    }
    this.setToasts(markLimited([toast, ...others], this.limit))
    this.schedule(toast)
    return id
  }

  update = (
    id: string,
    updates: ToastUpdateOptions | ((previous: ToastObject) => ToastUpdateOptions),
  ) => {
    const previous = this.find(id)
    if (!previous || previous.transitionStatus === 'ending') return
    this.change(id, typeof updates === 'function' ? updates(previous) : updates, false)
  }

  private change(id: string, updates: ToastUpdateOptions, restart: boolean) {
    const previous = this.find(id)
    if (!previous) return
    const { id: _id, ...rest } = { id, ...updates }
    const next: ToastObject = {
      ...previous,
      ...rest,
      updateKey: (previous.updateKey ?? 0) + 1,
    }
    this.setToasts(this.state.toasts.map((toast) => (toast.id === id ? next : toast)))
    const timed = 'timeout' in updates || previous.type !== next.type
    if (restart || timed || !this.timers.has(id)) {
      this.clearTimer(id)
      this.schedule(next)
    }
  }

  close = (id?: string, reason: ToastCloseReason = 'dismiss') => {
    const closing = this.state.toasts.filter(
      (toast) =>
        (id === undefined || toast.id === id) && toast.transitionStatus !== 'ending',
    )
    if (!closing.length) return
    let releasedPress = false
    for (const toast of closing) {
      this.clearTimer(toast.id)
      if (this.pressed.delete(toast.id)) releasedPress = true
    }
    const ids = new Set(closing.map((toast) => toast.id))
    const ending = (toast: ToastObject): ToastObject =>
      ids.has(toast.id) ? { ...toast, transitionStatus: 'ending', height: 0 } : toast
    this.setToasts(markLimited(this.state.toasts.map(ending), this.limit))
    if (releasedPress) this.syncTimers()
    for (const toast of closing) toast.onClose?.(reason)
  }

  // its part finished the exit
  remove(id: string) {
    const toast = this.find(id)
    if (toast?.transitionStatus !== 'ending') return
    const releasedPress = this.pressed.delete(id)
    this.setToasts(this.state.toasts.filter((item) => item.id !== id))
    if (releasedPress) this.syncTimers()
    toast.onRemove?.()
  }

  promise = <Value>(
    promise: Promise<Value>,
    options: ToastPromiseOptions<Value>,
  ): Promise<Value> => {
    const loading =
      typeof options.loading === 'string' ? { title: options.loading } : options.loading
    const id = this.add({ ...loading, type: 'loading' })
    return promise.then(
      (value) => {
        this.update(id, { ...stage(options.success, value), type: 'success' })
        return value
      },
      (error: unknown) => {
        this.update(id, { ...stage(options.error, error), type: 'error' })
        throw error
      },
    )
  }

  // its part mounted where nothing measures it, which ends the starting state
  started(id: string) {
    if (this.find(id)?.transitionStatus !== 'starting') return
    this.setToasts(
      this.state.toasts.map((item) =>
        item.id === id ? { ...item, transitionStatus: undefined } : item,
      ),
    )
  }

  // the measured height, which also ends the starting state
  measured(id: string, height: number) {
    const toast = this.find(id)
    if (!toast || toast.transitionStatus === 'ending') return
    if (toast.height === height && toast.transitionStatus === undefined) return
    this.setToasts(
      this.state.toasts.map((item) =>
        item.id === id ? { ...item, height, transitionStatus: undefined } : item,
      ),
    )
  }

  interact(next: Partial<Pick<State, 'hovering' | 'focused' | 'windowFocused'>>) {
    this.set(next)
    this.syncTimers()
  }

  press(id: string, pressed: boolean) {
    if (pressed) this.pressed.add(id)
    else this.pressed.delete(id)
    this.syncTimers()
  }

  private syncTimers() {
    if (this.holding) this.pause()
    else this.resume()
  }

  private schedule(toast: ToastObject) {
    const delay = toast.timeout ?? this.timeout
    if (toast.type === 'loading' || delay <= 0) return
    const timer: Timer = { timeout: undefined, start: Date.now(), remaining: delay }
    this.timers.set(toast.id, timer)
    if (this.holding) this.paused = true
    else timer.timeout = setTimeout(() => this.fire(toast.id), delay)
  }

  private fire(id: string) {
    this.timers.delete(id)
    this.close(id, 'timeout')
  }

  private clearTimer(id: string) {
    clearTimeout(this.timers.get(id)?.timeout)
    this.timers.delete(id)
  }

  private pause() {
    if (this.paused) return
    this.paused = true
    for (const timer of this.timers.values()) {
      if (!timer.timeout) continue
      clearTimeout(timer.timeout)
      timer.timeout = undefined
      timer.remaining = Math.max(timer.remaining - (Date.now() - timer.start), 0)
    }
  }

  private resume() {
    if (!this.paused) return
    this.paused = false
    for (const [id, timer] of this.timers) {
      timer.start = Date.now()
      timer.timeout = setTimeout(() => this.fire(id), timer.remaining)
    }
  }

  dispose() {
    for (const timer of this.timers.values()) clearTimeout(timer.timeout)
    this.timers.clear()
  }

  // takes the events of a manager made outside React
  follow(manager: ToastManager) {
    return manager.subscribe((event: ToastManagerEvent) => {
      if (event.action === 'add') this.add(event.options)
      else if (event.action === 'close') this.close(event.id)
      else if (event.action === 'update') this.update(event.id, event.updates)
      else event.run(this)
    })
  }
}

export function createToastManager(): ToastManager {
  const listeners = new Set<(event: ToastManagerEvent) => void>()
  const emit = (event: ToastManagerEvent) => {
    for (const listener of listeners) listener(event)
  }
  return {
    subscribe: (listener) => {
      listeners.add(listener)
      return () => {
        listeners.delete(listener)
      }
    },
    add: (options) => {
      const id = options.id ?? nextId()
      emit({ action: 'add', options: { ...options, id } })
      return id
    },
    close: (id) => emit({ action: 'close', id }),
    update: (id, updates) => emit({ action: 'update', id, updates }),
    promise: <Value>(promise: Promise<Value>, options: ToastPromiseOptions<Value>) => {
      let handled = promise
      emit({
        action: 'promise',
        run: (promiser) => {
          handled = promiser.promise(promise, options)
        },
      })
      return handled
    },
  }
}
