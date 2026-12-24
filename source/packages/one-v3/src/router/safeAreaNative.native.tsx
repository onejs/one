import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  SafeAreaContextProvider,
  type SafeAreaEvent,
} from '@one/runtime/ios/native-safe-area'
import { windowSafeAreaMetrics } from '@one/runtime/native/safe-area-observer'
import { NativeView as View } from '@one/runtime/native/view'
import { runWithDiscreteEventPriority } from '@one/runtime/web/react-client'
import { startTransition, useContext, useLayoutEffect, useRef } from 'react'
import { nativeViewProps, type WebViewProps } from '../platform/viewAttributes'
import {
  emptyMetrics,
  SafeAreaInsetsContext,
  SafeAreaMetricsProvider,
  safeAreaEdges,
  safeAreaEdgeMode,
  safeAreaSides,
  useSafeAreaFrame,
  useSafeAreaInsets,
  useSafeAreaMetrics,
  type SafeAreaInitialProps,
  type SafeAreaMetrics,
  type SafeAreaViewOptions,
} from './safeArea'
import type { ViewProps } from '../style/nativeStyleTypes'
import type {} from '@one/runtime/native/hostCallContract'

type SafeAreaProviderProps = SafeAreaInitialProps & ViewProps

export const initialWindowMetrics =
  typeof __peachCall === 'function' ? windowSafeAreaMetrics() : null
export const initialWindowSafeAreaInsets = initialWindowMetrics?.insets

declare global {
  var __tamagui_safe_area__:
    | {
        didSetup: boolean
        enabled: boolean
        useSafeAreaInsets: (() => SafeAreaMetrics['insets']) | null
        useSafeAreaFrame: (() => SafeAreaMetrics['frame']) | null
        initialMetrics: SafeAreaMetrics | null
      }
    | undefined
  var __tamagui_safe_area_subscriptions__: { listeners: Set<() => void> } | undefined
}

function publishTamaguiSafeArea(metrics: SafeAreaMetrics | null) {
  const current = (globalThis.__tamagui_safe_area__ ??= {
    didSetup: true,
    enabled: true,
    useSafeAreaInsets,
    useSafeAreaFrame,
    initialMetrics: null,
  })
  current.didSetup = true
  current.enabled = true
  current.useSafeAreaInsets = useSafeAreaInsets
  current.useSafeAreaFrame = useSafeAreaFrame
  if (current.initialMetrics === metrics) return
  current.initialMetrics = metrics
  globalThis.__tamagui_safe_area_subscriptions__?.listeners.forEach((listener) =>
    listener(),
  )
}

publishTamaguiSafeArea(initialWindowMetrics)

export function SafeAreaProvider({
  children,
  style,
  initialMetrics,
  initialSafeAreaInsets,
  ...props
}: SafeAreaProviderProps) {
  const isRoot = useContext(SafeAreaInsetsContext) === null
  const settled = useRef(false)
  const { metrics, frameStore, update } = useSafeAreaMetrics(
    { initialMetrics, initialSafeAreaInsets },
    initialWindowMetrics ?? emptyMetrics,
  )
  const committedInsets = useRef(metrics.insets)
  useLayoutEffect(() => {
    committedInsets.current = metrics.insets
    if (isRoot) publishTamaguiSafeArea(metrics)
  }, [isRoot, metrics])
  return (
    <SafeAreaContextProvider
      {...props}
      preserveChildHitTesting={isRoot}
      style={[{ flex: 1 }, style]}
      onInsetsChange={(event: SafeAreaEvent) => {
        const next = event.nativeEvent.insets
        const prev = committedInsets.current
        const insetsChanged =
          next.top !== prev.top ||
          next.right !== prev.right ||
          next.bottom !== prev.bottom ||
          next.left !== prev.left
        if (!settled.current || insetsChanged) {
          settled.current = true
          runWithDiscreteEventPriority(() => update(event.nativeEvent), false)
          return
        }
        startTransition(() => update(event.nativeEvent))
      }}
    >
      <SafeAreaMetricsProvider metrics={metrics} frameStore={frameStore}>
        {children}
      </SafeAreaMetricsProvider>
    </SafeAreaContextProvider>
  )
}

export function SafeAreaView({
  style,
  mode = 'padding',
  edges,
  ...props
}: WebViewProps<ViewProps> & SafeAreaViewOptions) {
  const insets =
    useContext(SafeAreaInsetsContext) ??
    initialWindowMetrics?.insets ??
    emptyMetrics.insets
  const flattened = flattenStyleObject(style)
  const resolved: Record<string, number> = {}
  for (const edge of safeAreaEdges) {
    const kind = safeAreaEdgeMode(edges, edge)
    if (kind === 'off') continue
    const side = safeAreaSides[mode][edge]
    const axis = edge === 'top' || edge === 'bottom' ? 'Vertical' : 'Horizontal'
    const amount: unknown =
      flattened &&
      (Reflect.get(flattened, side) ??
        Reflect.get(flattened, `${mode}${axis}`) ??
        Reflect.get(flattened, mode))
    const value = typeof amount === 'number' ? amount : 0
    resolved[side] =
      kind === 'maximum' ? Math.max(value, insets[edge]) : value + insets[edge]
  }
  return <View {...nativeViewProps(props)} style={[style, resolved]} />
}

export * from './safeArea'

export const SafeArea = Object.freeze({
  Provider: SafeAreaProvider,
  View: SafeAreaView,
  initialMetrics: initialWindowMetrics,
})
