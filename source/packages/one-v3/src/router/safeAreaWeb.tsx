import {
  startTransition,
  useEffect,
  type ComponentPropsWithRef,
  type CSSProperties,
  type ReactNode,
} from 'react'
import {
  SafeAreaMetricsProvider,
  emptyMetrics,
  safeAreaEdgeMode,
  safeAreaEdges,
  safeAreaSides,
  useSafeAreaInsets,
  useSafeAreaMetrics,
  type Metrics,
  type SafeAreaInitialProps,
  type SafeAreaMetrics,
  type SafeAreaViewOptions,
} from './safeArea'
import type { StyleProp, ViewStyle } from '../style/nativeStyleTypes'

type WebStyle = CSSProperties | StyleProp<ViewStyle>
type InsetAxis =
  | 'paddingVertical'
  | 'paddingHorizontal'
  | 'marginVertical'
  | 'marginHorizontal'

function flattenStyle(
  style: unknown,
): CSSProperties & Partial<Record<InsetAxis, number | string>> {
  const entries: unknown[] = Array.isArray(style) ? style.flat(Infinity) : [style]
  return Object.assign(
    {},
    ...entries.filter((entry) => entry && typeof entry === 'object'),
  )
}

type SafeAreaProviderProps = SafeAreaInitialProps & {
  children?: ReactNode
  style?: WebStyle
}

export const initialWindowMetrics = null
export const initialWindowSafeAreaInsets = null

const viewportListeners = new Set<(metrics: Metrics) => void>()
let viewportMetrics: Metrics | undefined
let stopMeasuringViewport: (() => void) | undefined

function viewportFrame() {
  const { clientWidth: width, clientHeight: height } = document.documentElement
  return { x: 0, y: 0, width, height }
}

export function initialSPAViewportMetrics(): Metrics {
  return { insets: emptyMetrics.insets, frame: viewportFrame() }
}

function publishViewport(update: () => void) {
  // preserve the server markup while the route below the provider hydrates.
  if (process.env.NODE_ENV === 'production') startTransition(update)
  else update()
}

function observeViewport() {
  const probe = document.createElement('div')
  Object.assign(probe.style, {
    position: 'fixed',
    visibility: 'hidden',
    pointerEvents: 'none',
    paddingTop: 'env(safe-area-inset-top)',
    paddingRight: 'env(safe-area-inset-right)',
    paddingBottom: 'env(safe-area-inset-bottom)',
    paddingLeft: 'env(safe-area-inset-left)',
  })
  document.body.append(probe)
  function measure() {
    const style = window.getComputedStyle(probe)
    const next: Metrics = {
      insets: {
        top: Number.parseFloat(style.paddingTop) || 0,
        right: Number.parseFloat(style.paddingRight) || 0,
        bottom: Number.parseFloat(style.paddingBottom) || 0,
        left: Number.parseFloat(style.paddingLeft) || 0,
      },
      frame: viewportFrame(),
    }
    const current = viewportMetrics
    if (
      current?.frame.width === next.frame.width &&
      current.frame.height === next.frame.height &&
      safeAreaEdges.every((edge) => current.insets[edge] === next.insets[edge])
    )
      return
    viewportMetrics = next
    publishViewport(() => {
      for (const update of viewportListeners) update(next)
    })
  }
  const observer = new ResizeObserver(measure)
  observer.observe(probe, { box: 'border-box' })
  observer.observe(document.documentElement)
  return () => {
    observer.disconnect()
    probe.remove()
  }
}

function subscribeViewport(update: (metrics: Metrics) => void) {
  viewportListeners.add(update)
  stopMeasuringViewport ??= observeViewport()
  const measured = viewportMetrics
  if (measured) publishViewport(() => update(measured))
  return () => {
    viewportListeners.delete(update)
    if (viewportListeners.size) return
    stopMeasuringViewport?.()
    stopMeasuringViewport = undefined
    viewportMetrics = undefined
  }
}

export function SafeAreaProvider({ children, style, ...initial }: SafeAreaProviderProps) {
  const { metrics, frameStore, update } = useSafeAreaMetrics(initial)
  useEffect(() => subscribeViewport(update), [update])
  return (
    <SafeAreaMetricsProvider metrics={metrics} frameStore={frameStore}>
      {style ? <div style={flattenStyle(style)}>{children}</div> : children}
    </SafeAreaMetricsProvider>
  )
}

export function SafeAreaView({
  edges,
  mode = 'padding',
  style,
  ...props
}: Omit<ComponentPropsWithRef<'div'>, 'style'> &
  SafeAreaViewOptions & { style?: WebStyle }) {
  const insets = useSafeAreaInsets()
  const {
    paddingVertical,
    paddingHorizontal,
    marginVertical,
    marginHorizontal,
    ...applied
  } = flattenStyle(style)
  for (const edge of safeAreaEdges) {
    const kind = safeAreaEdgeMode(edges, edge)
    const side = safeAreaSides[mode][edge]
    const vertical = edge === 'top' || edge === 'bottom'
    const axis =
      mode === 'margin'
        ? vertical
          ? marginVertical
          : marginHorizontal
        : vertical
          ? paddingVertical
          : paddingHorizontal
    if (kind === 'off') {
      if (applied[side] === undefined && axis !== undefined) applied[side] = axis
      continue
    }
    const value = applied[side] ?? axis ?? applied[mode] ?? 0
    const css = typeof value === 'number' ? `${value}px` : value
    applied[side] =
      kind === 'maximum'
        ? `max(${css}, ${insets[edge]}px)`
        : `calc(${css} + ${insets[edge]}px)`
  }
  // a View, as in React Native mode and react-native-web: a flex column its children can fill
  return (
    <div
      {...props}
      style={{
        display: 'flex',
        flexDirection: 'column',
        minWidth: 0,
        minHeight: 0,
        ...applied,
      }}
    />
  )
}

export * from './safeArea'

// native platforms measure the window before the first render
export const SafeArea: Readonly<{
  Provider: typeof SafeAreaProvider
  View: typeof SafeAreaView
  initialMetrics: SafeAreaMetrics | null
}> = Object.freeze({
  Provider: SafeAreaProvider,
  View: SafeAreaView,
  initialMetrics: initialWindowMetrics,
})
