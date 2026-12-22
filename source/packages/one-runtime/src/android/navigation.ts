import { emitDeviceEvent } from '../native/device-events'

type BackHandler = () => void
type AlertHandler = (action: 'dismissed' | 'buttonClicked', key?: number) => void
interface AlertOptions {
  title?: string
  message?: string
  buttonPositive?: string
  buttonNegative?: string
  buttonNeutral?: string
  items?: string[]
  cancelable?: boolean
}

declare global {
  var peachHeadless: boolean | undefined
  var peachAttachScene: (() => void) | undefined
}

// a background job starts the program with no window, as iOS does for a background
// launch: the native setup file runs, and the app waits for the first activity
export function androidSceneReady() {
  if (!globalThis.peachHeadless) return Promise.resolve()
  return new Promise<void>((resolve) => {
    globalThis.peachAttachScene = () => {
      globalThis.peachHeadless = false
      globalThis.peachAttachScene = undefined
      resolve()
    }
  })
}

declare global {
  function __peachCall(op: 'initialURL'): string | null
  function __peachCall(op: 'canOpenURL', url: string): boolean
  function __peachCall(op: 'openURL', url: string): boolean
  function __peachCall(
    op: 'openAndroidFile',
    uri: string,
    mimeType?: string,
  ): string | null
  function __peachCall(op: 'openSettings'): boolean
  function __peachCall(op: 'setBackHandler', callback: BackHandler | null): void
  function __peachCall(
    op: 'setLinkHandler',
    callback: ((url: string) => void) | null,
  ): void
  function __peachCall(
    op: 'showShare',
    title: string | undefined,
    message: string | undefined,
    dialogTitle: string | undefined,
  ): boolean
  function __peachCall(
    op: 'showAlert',
    title: string | undefined,
    message: string | undefined,
    positive: string | undefined,
    negative: string | undefined,
    neutral: string | undefined,
    items: string[] | undefined,
    cancelable: boolean,
    listener: AlertHandler,
  ): boolean
}

const linkListeners = new Set<(url: string) => void>()

export const androidLinking = {
  async initialURL() {
    return __peachCall('initialURL')
  },
  async open(url: string) {
    const opened: unknown = __peachCall('openURL', url)
    if (opened !== true) throw new Error(`No Android activity can open ${url}`)
  },
  subscribe(receive: (url: string) => void) {
    linkListeners.add(receive)
    return () => linkListeners.delete(receive)
  },
}

export async function openSettings() {
  if (!__peachCall('openSettings'))
    throw new Error('Android app settings are unavailable')
}

export async function openFile(uri: string, mimeType?: string) {
  const error = __peachCall('openAndroidFile', uri, mimeType)
  if (error !== null) throw new Error(error)
}

export async function openShare({
  title,
  message,
  url,
}: {
  title?: string
  message?: string
  url?: string
}) {
  const content = [message, url].filter(Boolean).join('\n')
  if (!__peachCall('showShare', title, content, undefined))
    throw new Error('Failed to open share dialog')
}

export function showAndroidAlert(options: AlertOptions, onAction: AlertHandler): boolean {
  return __peachCall(
    'showAlert',
    options.title,
    options.message,
    options.buttonPositive,
    options.buttonNegative,
    options.buttonNeutral,
    options.items,
    options.cancelable ?? true,
    onAction,
  )
}

__peachCall('setLinkHandler', (url) => {
  for (const receive of [...linkListeners]) receive(url)
  emitDeviceEvent('url', { url })
})

// the page takes a back press while it has a handler; without one it goes to android, where the
// focused stack's fragment manager pops its top screen or the system leaves the app
function setAndroidBackHandler(callback: BackHandler | null) {
  routeBack = callback
  updateBackHandler()
}

let routeBack: BackHandler | null = null
let installedBack: BackHandler | null = null
const overlayBack = new Set<() => void>()
const dismissOverlay = () => [...overlayBack].at(-1)?.()

function updateBackHandler() {
  const callback = overlayBack.size ? dismissOverlay : routeBack
  if (callback === installedBack) return
  installedBack = callback
  __peachCall('setBackHandler', callback)
}

export function addAndroidBackHandler(handler: () => void) {
  overlayBack.add(handler)
  updateBackHandler()
  return () => {
    overlayBack.delete(handler)
    updateBackHandler()
  }
}

// the screens a focused stack can go back to, by key
const stackBacks = new Set<string>()
let router: { changed(): void; popped(from: string, to: string): boolean } | undefined
let guarded = false
const guardListeners = new Set<() => void>()

export const androidBackGuarded = () => guarded
export function subscribeAndroidBackGuard(listener: () => void) {
  guardListeners.add(listener)
  return () => guardListeners.delete(listener)
}

export function addAndroidStackBack(key: string) {
  stackBacks.add(key)
  router?.changed()
  return () => {
    stackBacks.delete(key)
    router?.changed()
  }
}

// whether the router followed android's own pop; undefined without a router. it refuses one that
// a newer navigation or a blocker overtook, and the stack then goes back to the router's screens
export const androidStackPopped = (from: string, to: string) => router?.popped(from, to)

interface RouterBack {
  from?: string
  screen?: string
  run(completedNatively: boolean): void
}

// the router says where back goes. android pops the focused stack by itself where that is the
// screen under it and nothing on the page may refuse; every other press goes to `press`
export function connectAndroidBack<Action extends RouterBack>(
  back: () => Action | undefined,
  mayRefuse: (action: Action | undefined) => boolean,
  press: () => void,
) {
  const changed = () => {
    const action = back()
    const native =
      !action || (action.screen !== undefined && stackBacks.has(action.screen))
    const held = mayRefuse(action)
    setAndroidBackHandler(native && !held ? null : press)
    if (guarded !== held) {
      guarded = held
      for (const listener of guardListeners) listener()
    }
  }
  router = {
    changed,
    popped(from, to) {
      const action = back()
      if (action?.from !== from || action.screen !== to || mayRefuse(action)) return false
      action.run(true)
      return true
    },
  }
  changed()
  return {
    changed,
    remove() {
      router = undefined
      guarded = false
      setAndroidBackHandler(null)
    },
  }
}
