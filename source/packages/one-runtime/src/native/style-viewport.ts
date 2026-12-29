import type { PeachDevice, StyleViewport } from './deviceContract'

export type DeviceMetrics = {
  window: { width: number; height: number; scale: number }
  screen: { width: number; height: number; scale: number }
  fontScale?: number
  contentSizeCategory: number
  dark: boolean
  // the page's own color-scheme, null while it follows the device
  pageScheme?: 'light' | 'dark' | null
  reducedMotion?: boolean
  highContrast?: boolean
  isIPhoneX_deprecated: boolean
  safeArea: { top: number; right: number; bottom: number; left: number }
  cornerRadii: PeachDevice['cornerRadii']
  safeAreaCornerRadius?: number
}

declare global {
  var peachDevice: PeachDevice
  var peachDeviceMetricsChanged: (metrics: DeviceMetrics) => void
}

const listeners = new Set<() => void>()
const metricsListeners = new Set<(metrics: DeviceMetrics) => void>()
let reducedMotion: boolean | undefined
let highContrast: boolean | undefined
let ownScheme: 'light' | 'dark' | null = null

globalThis.peachDeviceMetricsChanged = (metrics) => {
  const nextScheme = metrics.pageScheme ?? null
  const styleViewportChanged =
    peachDevice.dark !== metrics.dark ||
    peachDevice.width !== metrics.window.width ||
    peachDevice.height !== metrics.window.height ||
    peachDevice.scale !== metrics.window.scale ||
    ownScheme !== nextScheme ||
    reducedMotion !== metrics.reducedMotion ||
    highContrast !== metrics.highContrast
  ownScheme = nextScheme
  reducedMotion = metrics.reducedMotion
  highContrast = metrics.highContrast
  Object.assign(peachDevice, {
    ...metrics.window,
    dark: metrics.dark,
    safeTop: metrics.safeArea.top,
    safeRight: metrics.safeArea.right,
    safeBottom: metrics.safeArea.bottom,
    safeLeft: metrics.safeArea.left,
    cornerRadii: metrics.cornerRadii,
  })
  if (styleViewportChanged) for (const change of listeners) change()
  for (const listener of metricsListeners) listener(metrics)
}

// a shared runtime's windows report appearance to their own cores; the system scheme
// every window reads follows them here
export function setStyleScheme(dark: boolean) {
  if (peachDevice.dark === dark) return
  peachDevice.dark = dark
  for (const change of listeners) change()
}

export function styleViewport(): StyleViewport {
  const { width, height, scale, dark } = globalThis.peachDevice
  return { width, height, scale, dark }
}

// the scheme the page is drawn in
export function pageScheme() {
  return ownScheme ?? (globalThis.peachDevice.dark ? 'dark' : 'light')
}

export function observeStyleViewport(change: () => void): () => void {
  listeners.add(change)
  return () => listeners.delete(change)
}

export function observeDeviceMetrics(listener: (metrics: DeviceMetrics) => void) {
  metricsListeners.add(listener)
  return () => metricsListeners.delete(listener)
}
