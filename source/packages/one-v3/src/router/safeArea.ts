import {
  createContext,
  createElement,
  useCallback,
  useContext,
  useState,
  useRef,
  useSyncExternalStore,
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

export interface SafeAreaFrameStore {
  get: () => Rect
  subscribe: (listener: () => void) => () => void
  set: (next: Rect) => void
}

function createSafeAreaFrameStore(initial: Rect): SafeAreaFrameStore {
  let current = initial
  const listeners = new Set<() => void>()
  return {
    get: () => current,
    subscribe(listener) {
      listeners.add(listener)
      return () => {
        listeners.delete(listener)
      }
    },
    set(next) {
      if (
        current.x === next.x &&
        current.y === next.y &&
        current.width === next.width &&
        current.height === next.height
      )
        return
      current = next
      if (listeners.size === 0) return
      for (const listener of listeners) listener()
    },
  }
}

const noopSubscribe = () => () => {}
const getEmptyFrame = () => emptyMetrics.frame

export const SafeAreaInsetsContext = createContext<EdgeInsets | null>(null)
export const SafeAreaFrameContext = createContext<Rect | null>(null)
const SafeAreaFrameStoreContext = createContext<SafeAreaFrameStore | null>(null)
const SafeAreaCornerRadiusContext = createContext<number | null>(null)
export const SafeAreaContext = SafeAreaInsetsContext
export const SafeAreaConsumer = SafeAreaInsetsContext.Consumer

export type SafeAreaInitialProps = {
  initialMetrics?: Metrics | null
  initialSafeAreaInsets?: EdgeInsets | null
}

export function SafeAreaMetricsProvider({
  metrics,
  frameStore,
  children,
}: {
  metrics: Metrics
  frameStore?: SafeAreaFrameStore
  children: ReactNode
}) {
  const content = createElement(
    SafeAreaInsetsContext,
    { value: metrics.insets },
    createElement(
      SafeAreaCornerRadiusContext,
      { value: metrics.cornerRadius ?? 0 },
      children,
    ),
  )
  if (frameStore) {
    return createElement(SafeAreaFrameStoreContext, { value: frameStore }, content)
  }
  return createElement(SafeAreaFrameContext, { value: metrics.frame }, content)
}

export function useSafeAreaMetrics(
  { initialMetrics, initialSafeAreaInsets }: SafeAreaInitialProps,
  defaults = emptyMetrics,
) {
  const insets = useContext(SafeAreaInsetsContext)
  const parentStore = useContext(SafeAreaFrameStoreContext)
  const parentFrame = useContext(SafeAreaFrameContext)
  const parentRadius = useContext(SafeAreaCornerRadiusContext)
  const [frameStore] = useState(() =>
    createSafeAreaFrameStore(
      initialMetrics?.frame ?? parentStore?.get() ?? parentFrame ?? defaults.frame,
    ),
  )
  const [metrics, setMetrics] = useState(() => ({
    cornerRadius:
      initialMetrics?.cornerRadius ?? parentRadius ?? defaults.cornerRadius ?? 0,
    insets: initialMetrics?.insets ?? initialSafeAreaInsets ?? insets ?? defaults.insets,
    frame: frameStore.get(),
  }))
  const latest = useRef(metrics)
  const update = useCallback(
    (next: Metrics) => {
      frameStore.set(next.frame)
      const previous = latest.current
      const nextInsets = safeAreaEdges.every(
        (edge) => previous.insets[edge] === next.insets[edge],
      )
        ? previous.insets
        : next.insets
      const cornerRadius = next.cornerRadius ?? 0
      if (nextInsets === previous.insets && cornerRadius === previous.cornerRadius) return
      latest.current = { insets: nextInsets, frame: frameStore.get(), cornerRadius }
      setMetrics(latest.current)
    },
    [frameStore],
  )
  return { metrics, frameStore, update }
}

export function useSafeAreaInsets() {
  return useContext(SafeAreaInsetsContext) ?? emptyMetrics.insets
}

export function useOptionalSafeAreaFrame(enabled: boolean): Rect {
  const store = useContext(SafeAreaFrameStoreContext)
  const fallback = useContext(SafeAreaFrameContext)
  const synced = useSyncExternalStore(
    enabled && store ? store.subscribe : noopSubscribe,
    enabled && store ? store.get : getEmptyFrame,
    enabled && store ? store.get : getEmptyFrame,
  )
  if (!enabled) return emptyMetrics.frame
  return store ? synced : (fallback ?? emptyMetrics.frame)
}

export function useSafeAreaFrame(): Rect {
  return useOptionalSafeAreaFrame(true)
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
