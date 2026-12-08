import {
  createContext,
  createElement,
  useCallback,
  useContext,
  useState,
  useRef,
  type ComponentType,
  type ReactNode,
} from 'react'

export interface SafeAreaMetrics {
  cornerRadius?: number
  insets: { top: number; right: number; bottom: number; left: number }
  frame: { x: number; y: number; width: number; height: number }
}

export type EdgeInsets = SafeAreaMetrics['insets']
export type Rect = SafeAreaMetrics['frame']
export type Metrics = SafeAreaMetrics
export type Edge = keyof EdgeInsets
export type EdgeMode = 'additive' | 'maximum' | 'off'
type EdgeRecord = Partial<Record<Edge, EdgeMode>>
export type Edges = readonly Edge[] | Readonly<EdgeRecord>

export type SafeAreaViewOptions = {
  mode?: 'padding' | 'margin'
  edges?: Edges
}

export const safeAreaEdges: readonly Edge[] = ['top', 'right', 'bottom', 'left']
export const safeAreaSides = {
  padding: {
    top: 'paddingTop',
    right: 'paddingRight',
    bottom: 'paddingBottom',
    left: 'paddingLeft',
  },
  margin: {
    top: 'marginTop',
    right: 'marginRight',
    bottom: 'marginBottom',
    left: 'marginLeft',
  },
} as const

export function safeAreaEdgeMode(
  edges: SafeAreaViewOptions['edges'],
  edge: Edge,
): EdgeMode {
  if (!edges) return 'additive'
  if (Symbol.iterator in edges) return edges.includes(edge) ? 'additive' : 'off'
  return edges[edge] ?? 'off'
}

export const emptyMetrics: SafeAreaMetrics = {
  insets: { top: 0, right: 0, bottom: 0, left: 0 },
  frame: { x: 0, y: 0, width: 0, height: 0 },
}

export const SafeAreaInsetsContext = createContext<EdgeInsets | null>(null)
export const SafeAreaFrameContext = createContext<Rect | null>(null)
const SafeAreaCornerRadiusContext = createContext<number | null>(null)
export const SafeAreaContext = SafeAreaInsetsContext
export const SafeAreaConsumer = SafeAreaInsetsContext.Consumer

export type SafeAreaInitialProps = {
  initialMetrics?: Metrics | null
  initialSafeAreaInsets?: EdgeInsets | null
}

export function SafeAreaMetricsProvider({
  metrics,
  children,
}: {
  metrics: Metrics
  children: ReactNode
}) {
  return createElement(
    SafeAreaFrameContext,
    { value: metrics.frame },
    createElement(
      SafeAreaInsetsContext,
      { value: metrics.insets },
      createElement(
        SafeAreaCornerRadiusContext,
        { value: metrics.cornerRadius ?? 0 },
        children,
      ),
    ),
  )
}

export function useSafeAreaMetrics(
  { initialMetrics, initialSafeAreaInsets }: SafeAreaInitialProps,
  defaults = emptyMetrics,
) {
  const insets = useContext(SafeAreaInsetsContext)
  const frame = useContext(SafeAreaFrameContext)
  const parentRadius = useContext(SafeAreaCornerRadiusContext)
  const [metrics, setMetrics] = useState(() => ({
    cornerRadius:
      initialMetrics?.cornerRadius ?? parentRadius ?? defaults.cornerRadius ?? 0,
    insets: initialMetrics?.insets ?? initialSafeAreaInsets ?? insets ?? defaults.insets,
    frame: initialMetrics?.frame ?? frame ?? defaults.frame,
  }))
  const latest = useRef(metrics)
  const update = useCallback((next: Metrics) => {
    const previous = latest.current
    const insets = safeAreaEdges.every(
      (edge) => previous.insets[edge] === next.insets[edge],
    )
      ? previous.insets
      : next.insets
    const frame =
      previous.frame.x === next.frame.x &&
      previous.frame.y === next.frame.y &&
      previous.frame.width === next.frame.width &&
      previous.frame.height === next.frame.height
        ? previous.frame
        : next.frame
    const cornerRadius = next.cornerRadius ?? 0
    if (
      insets === previous.insets &&
      frame === previous.frame &&
      cornerRadius === previous.cornerRadius
    )
      return
    latest.current = { insets, frame, cornerRadius }
    setMetrics(latest.current)
  }, [])
  return { metrics, update }
}

export function useSafeAreaInsets() {
  return useContext(SafeAreaInsetsContext) ?? emptyMetrics.insets
}

export function useSafeAreaFrame() {
  return useContext(SafeAreaFrameContext) ?? emptyMetrics.frame
}

export function useSafeAreaCornerRadius(): number {
  const radius = useContext(SafeAreaCornerRadiusContext)
  if (radius === null)
    throw new Error('useSafeAreaCornerRadius requires a SafeAreaProvider')
  return radius
}

export const useSafeArea = useSafeAreaInsets
export type WithSafeAreaInsetsProps = { insets: EdgeInsets }

export function withSafeAreaInsets<Props extends object>(
  Component: ComponentType<Props & WithSafeAreaInsetsProps>,
) {
  return function WithSafeAreaInsets(props: Props) {
    return createElement(Component, { ...props, insets: useSafeAreaInsets() })
  }
}
