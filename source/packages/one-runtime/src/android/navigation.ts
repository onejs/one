import { emitDeviceEvent } from '../native/device-events'

export type BackPhase = 0 | 1 | 2 | 3
type BackHandler = (phase: BackPhase, progress: number, edge: number) => void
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
  function __peachCall(
    op: 'setBackHandler',
    callback: BackHandler | null,
    predictive: boolean,
  ): void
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

// predictive back animates the route away under the gesture; a handler without it only hears the commit
export function setAndroidBackHandler(callback: BackHandler | null, predictive = true) {
  routeBack = callback
  routePredictive = predictive
  updateBackHandler()
}

let routeBack: BackHandler | null = null
let routePredictive = true
let installedBack: BackHandler | null = null
const overlayBack = new Set<() => void>()
const dismissOverlay: BackHandler = (phase) => {
  if (phase === 3) [...overlayBack].at(-1)?.()
}

function updateBackHandler() {
  const callback = overlayBack.size ? dismissOverlay : routeBack
  if (callback === installedBack) return
  installedBack = callback
  __peachCall('setBackHandler', callback, callback !== dismissOverlay && routePredictive)
}

export function addAndroidBackHandler(handler: () => void) {
  overlayBack.add(handler)
  updateBackHandler()
  return () => {
    overlayBack.delete(handler)
    updateBackHandler()
  }
}
