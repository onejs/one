import { createContext, use, useEffect, useSyncExternalStore } from 'react'
import { configureCommands, installNativeCommands } from '../commands/runtime'
import { resolveHref } from '../router/navigation'
import type { CommandRole } from '../commands/definitions'
import type {
  DesktopDeclaration,
  OpenWindowOptions,
  WindowAppearance,
  WindowKind,
  WindowLevel,
  WindowMode,
  WindowParams,
  WindowRef,
  WindowSize,
  WindowSizeOptions,
  WindowState,
} from './definitions'

type Outcome = 'closed' | 'prevented'
type CloseHandler = () => boolean | void | Promise<boolean | void>
type AppEvent = 'reopen' | 'beforeQuit' | 'openURL'
type AppHandler = (url?: string) => boolean | void | Promise<boolean | void>
type Listener = () => void
type Entry = {
  ref: WindowRef
  state: WindowState
  close: Set<CloseHandler>
}
export type OpenRequest = {
  id: string
  kind: string
  route: string
  params: Readonly<Record<string, string>>
  owner?: string
  presentation?: OpenWindowOptions['presentation']
}

declare global {
  function __peachDesktop(op: 'configure', value: DesktopDeclaration): void
  function __peachDesktop(op: 'open', request: OpenRequest): WindowState | null
  function __peachDesktop(op: 'focus', id: string): boolean
  function __peachDesktop(op: 'title', id: string, title: string): void
  function __peachDesktop(op: 'subtitle', id: string, subtitle: string): void
  function __peachDesktop(op: 'mode', id: string, mode: WindowMode): WindowMode | null
  function __peachDesktop(
    op: 'size',
    id: string,
    size: WindowSize,
    options?: WindowSizeOptions,
  ): WindowSize
  function __peachDesktop(op: 'level', id: string, level: WindowLevel): void
  function __peachDesktop(
    op: 'appearance',
    id: string,
    appearance: WindowAppearance,
  ): void
  function __peachDesktop(op: 'close', id: string): void
  function __peachDesktop(op: 'finishClose', id: string, allowed: boolean): void
  function __peachDesktop(op: 'quit'): void
  function __peachDesktop(op: 'finishQuit', allowed: boolean): void
  function __peachDesktop(op: 'commandRole', role: CommandRole, perform: boolean): boolean
  var peachDesktopUpdate: (id: string, state: WindowState) => void
  var peachDesktopClosed: (id: string) => void
  var peachDesktopCloseRequested: (id: string) => void
  var peachDesktopQuitRequested: () => void
  var peachDesktopReopen: () => void
  var peachDesktopStart: () => void
  var peachDesktopOpenURL: (url: string) => void
  var peachDesktopShowSettings: () => void
}

const entries = new Map<string, Entry>()
const closing = new Map<
  string,
  { promise: Promise<Outcome>; resolve(outcome: Outcome): void }
>()
const changeListeners = new Set<Listener>()
const listListeners = new Set<Listener>()
const appEvents = new Map<AppEvent, Set<AppHandler>>()
const opening = new Map<string, () => void>()
const modeRequests = new Map<string, { mode: WindowMode; done(mode: WindowMode): void }>()
let windows: readonly WindowRef[] = []
let desktop: DesktopDeclaration
export const DesktopWindow = createContext('')

function notify(listeners: Set<Listener>) {
  for (const listener of listeners) listener()
}

function publishWindows() {
  windows = Array.from(entries.values(), (entry) => entry.ref)
  notify(listListeners)
}

function subscribe(listeners: Set<Listener>, listener: Listener) {
  listeners.add(listener)
  return () => void listeners.delete(listener)
}

function windowID(kind: string, params: Readonly<Record<string, string>>) {
  if (kind === 'main' && !Object.keys(params).length) return 'main'
  return JSON.stringify([
    kind,
    Object.entries(params).sort(([a], [b]) => a.localeCompare(b)),
  ])
}

async function allows(handlers: Iterable<() => ReturnType<CloseHandler>>) {
  for (const handler of handlers) if ((await handler()) === false) return false
  return true
}

export function configureDesktop(
  declaration: DesktopDeclaration,
  platform: 'macos' | 'linux' = 'macos',
) {
  desktop = declaration
  const windowMenus = Object.fromEntries(
    Object.entries(desktop.windows).flatMap(([kind, window]) =>
      window.menu ? [[kind, window.menu]] : [],
    ),
  )
  if (desktop.commands || desktop.menu || Object.keys(windowMenus).length) {
    installNativeCommands(platform)
    configureCommands(
      desktop.commands ?? {},
      desktop.menu ?? [],
      platform === 'macos',
      windowMenus,
    )
  }
  if (platform === 'macos')
    globalThis.peachCommandRole = (role, perform) =>
      __peachDesktop('commandRole', role, perform)
  globalThis.peachDesktopUpdate = (id, state) => {
    const entry = entries.get(id)
    if (!entry) return
    entry.state = state
    const request = modeRequests.get(id)
    if (request?.mode === state.mode) {
      modeRequests.delete(id)
      request.done(state.mode)
    }
    notify(changeListeners)
  }
  globalThis.peachDesktopClosed = (id) => {
    const entry = entries.get(id)
    if (entry && entries.delete(id)) publishWindows()
    if (entry) modeRequests.get(id)?.done(entry.state.mode)
    modeRequests.delete(id)
    closeResult(id, 'closed')
  }
  globalThis.peachDesktopCloseRequested = (id) => {
    const handlers = entries.get(id)?.close ?? []
    void allows(handlers).then(
      (allowed) => {
        __peachDesktop('finishClose', id, allowed)
        if (!allowed) closeResult(id, 'prevented')
      },
      (error) => {
        console.error(error)
        __peachDesktop('finishClose', id, false)
        closeResult(id, 'prevented')
      },
    )
  }
  globalThis.peachDesktopQuitRequested = () => {
    void allows(appEvents.get('beforeQuit') ?? []).then(
      (allowed) => __peachDesktop('finishQuit', allowed),
      (error) => {
        console.error(error)
        __peachDesktop('finishQuit', false)
      },
    )
  }
  globalThis.peachDesktopReopen = () => {
    emit('reopen')
    if (!entries.get('main')?.state.visible) void openWindow('main').catch(console.error)
  }
  globalThis.peachDesktopStart = () => void openWindow('main').catch(console.error)
  globalThis.peachDesktopOpenURL = (url) => emit('openURL', url)
  globalThis.peachDesktopShowSettings = () => {
    for (const kind of Object.keys(desktop.windows)) {
      if (desktop.windows[kind]?.role !== 'settings') continue
      void openWindow(kind).catch(console.error)
      break
    }
  }
  __peachDesktop('configure', declaration)
}

function emit(event: AppEvent, url?: string) {
  for (const handler of appEvents.get(event) ?? [])
    void Promise.resolve(handler(url)).catch(console.error)
}

export async function openWindow<K extends WindowKind>(
  kind: K,
  params?: WindowParams<K>,
  options?: OpenWindowOptions,
): Promise<WindowRef> {
  const definition = desktop.windows[kind]
  if (!definition) throw new Error('Unknown window kind ' + kind)
  const fields = Object.fromEntries(
    Object.entries(params ?? {}).map(([key, value]) => [key, String(value)]),
  )
  const id = windowID(kind, fields)
  const existing = entries.get(id)
  if (existing) {
    __peachDesktop('focus', id)
    return existing.ref
  }
  const ref: WindowRef = { id, kind, params: fields }
  const route = resolveHref({ pathname: definition.route, params: fields })
  const state = __peachDesktop('open', {
    ...ref,
    route,
    owner: options?.owner?.id,
    presentation: options?.presentation,
  })
  if (!state) throw new Error('Could not open window ' + kind)
  entries.set(id, { ref, state, close: new Set() })
  opening.get(id)?.()
  opening.delete(id)
  publishWindows()
  return ref
}

// the native open call can mount a window's app before it returns the window's state
export function windowOpened(id: string) {
  if (entries.has(id)) return Promise.resolve()
  return new Promise<void>((resolve) => opening.set(id, resolve))
}

function closeResult(id: string, outcome: Outcome) {
  closing.get(id)?.resolve(outcome)
  closing.delete(id)
}

function closeWindow(id: string) {
  const current = closing.get(id)
  if (current) return current.promise
  if (!entries.has(id)) return Promise.resolve<Outcome>('closed')
  const { promise, resolve } = Promise.withResolvers<Outcome>()
  closing.set(id, { promise, resolve })
  __peachDesktop('close', id)
  return promise
}

export function useWindows(): readonly WindowRef[] {
  return useSyncExternalStore(
    (listener) => subscribe(listListeners, listener),
    () => windows,
  )
}

export function useDesktopWindowState(id: string) {
  return useSyncExternalStore(
    (listener) => subscribe(changeListeners, listener),
    () => entries.get(id)?.state,
  )
}

export function useDesktopWindowWidthAtLeast(
  id: string,
  breakpoint: number,
  enabled = true,
): boolean | undefined {
  return useSyncExternalStore(
    (listener) => (enabled ? subscribe(changeListeners, listener) : () => {}),
    () => {
      if (!enabled) return undefined
      const state = entries.get(id)?.state
      return state ? state.size[0] >= breakpoint : undefined
    },
  )
}

export function useWindow() {
  const id = use(DesktopWindow)
  const state = useDesktopWindowState(id)
  const entry = entries.get(id)
  if (!entry || !state) throw new Error('useWindow requires a desktop window')
  return {
    ref: entry.ref,
    state,
    focus: async (): Promise<'focused' | 'attention'> =>
      __peachDesktop('focus', id) ? 'focused' : 'attention',
    close: () => closeWindow(id),
    setSize: async (size: WindowSize, options?: WindowSizeOptions) =>
      options
        ? __peachDesktop('size', id, size, options)
        : __peachDesktop('size', id, size),
    setLevel: (level: WindowLevel) => __peachDesktop('level', id, level),
    setAppearance: (appearance: WindowAppearance) =>
      __peachDesktop('appearance', id, appearance),
    setTitle: (title: string) => __peachDesktop('title', id, title),
    setSubtitle: (subtitle: string) => __peachDesktop('subtitle', id, subtitle),
    setMode(mode: WindowMode) {
      modeRequests.get(id)?.done(state.mode)
      if (mode === state.mode) return Promise.resolve(mode)
      const { promise, resolve } = Promise.withResolvers<WindowMode>()
      modeRequests.set(id, { mode, done: resolve })
      const settled = __peachDesktop('mode', id, mode)
      if (settled) {
        modeRequests.delete(id)
        resolve(settled)
      }
      return promise
    },
    onCloseRequest(handler: CloseHandler) {
      entry.close.add(handler)
      return () => void entry.close.delete(handler)
    },
  }
}

export function useAppEvent(event: AppEvent, handler: AppHandler) {
  useEffect(() => {
    let listeners = appEvents.get(event)
    if (!listeners) appEvents.set(event, (listeners = new Set()))
    return subscribe(listeners, handler)
  }, [event, handler])
}

export function quitApp() {
  __peachDesktop('quit')
}

export function useDesktopCapabilities() {
  return { tray: false }
}
