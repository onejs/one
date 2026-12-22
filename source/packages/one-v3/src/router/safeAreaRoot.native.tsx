import {
  observeSafeArea,
  safeAreaMetrics,
  windowSafeAreaMetrics,
} from '@one/runtime/native/safe-area-observer'
import { observeDeviceMetrics } from '@one/runtime/native/style-viewport'
import { style } from '@one/runtime/web/client'
import { Observe } from '@one/runtime/web/coreContract'
import {
  Box,
  PeachInstance,
  runWithDiscreteEventPriority,
} from '@one/runtime/web/react-client'
import {
  startTransition,
  useLayoutEffect,
  useRef,
  useState,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import {
  SafeAreaMetricsProvider,
  safeAreaEdges,
  useSafeAreaMetrics,
  type SafeAreaInitialProps,
  type SafeAreaMetrics,
} from './safeArea'
import type { CSSProperties, RefObject } from 'react'

const fill = [style.number('flex', 1)]
export const initialWindowMetrics = windowSafeAreaMetrics()

let currentWindowMetrics: SafeAreaMetrics = initialWindowMetrics
const windowMetricsListeners = new Set<() => void>()

observeDeviceMetrics((device) => {
  const next: SafeAreaMetrics = {
    insets: device.safeArea,
    cornerRadius: device.safeAreaCornerRadius ?? currentWindowMetrics.cornerRadius ?? 0,
    frame: { x: 0, y: 0, width: device.window.width, height: device.window.height },
  }
  if (
    currentWindowMetrics.insets.top === next.insets.top &&
    currentWindowMetrics.insets.right === next.insets.right &&
    currentWindowMetrics.insets.bottom === next.insets.bottom &&
    currentWindowMetrics.insets.left === next.insets.left &&
    currentWindowMetrics.frame.width === next.frame.width &&
    currentWindowMetrics.frame.height === next.frame.height &&
    currentWindowMetrics.cornerRadius === next.cornerRadius
  )
    return
  currentWindowMetrics = next
  for (const listener of windowMetricsListeners) listener()
})

function subscribeWindowMetrics(listener: () => void) {
  windowMetricsListeners.add(listener)
  return () => {
    windowMetricsListeners.delete(listener)
  }
}

function readWindowMetrics(): SafeAreaMetrics {
  // read live peachDevice synchronously if a rotation updated it before metricsListeners ran
  const live = windowSafeAreaMetrics()
  if (
    currentWindowMetrics.insets.top !== live.insets.top ||
    currentWindowMetrics.insets.right !== live.insets.right ||
    currentWindowMetrics.insets.bottom !== live.insets.bottom ||
    currentWindowMetrics.insets.left !== live.insets.left ||
    currentWindowMetrics.frame.width !== live.frame.width ||
    currentWindowMetrics.frame.height !== live.frame.height
  ) {
    currentWindowMetrics = live
  }
  return currentWindowMetrics
}

function useObservedSafeArea(initial: SafeAreaInitialProps, ref: RefObject<unknown>) {
  const windowMetrics = useSyncExternalStore(
    subscribeWindowMetrics,
    readWindowMetrics,
    () => initialWindowMetrics,
  )
  const {
    metrics: observed,
    frameStore,
    update,
  } = useSafeAreaMetrics(initial, windowMetrics)
  const delivered = useRef<SafeAreaMetrics['insets'] | null>(null)
  const [fullWindow, setFullWindow] = useState(() => {
    const f = frameStore.get()
    return (
      f.x === 0 &&
      f.y === 0 &&
      f.width === windowMetrics.frame.width &&
      f.height === windowMetrics.frame.height
    )
  })
  const fullWindowRef = useRef(fullWindow)
  const priorWindow = useRef({
    width: windowMetrics.frame.width,
    height: windowMetrics.frame.height,
  })
  useLayoutEffect(() => {
    fullWindowRef.current = fullWindow
    if (fullWindow) frameStore.set(windowMetrics.frame)
    return subscribeWindowMetrics(() => {
      if (fullWindowRef.current) frameStore.set(readWindowMetrics().frame)
    })
  }, [fullWindow, frameStore, windowMetrics.frame])
  useLayoutEffect(() => {
    const target = ref.current
    if (!(target instanceof PeachInstance))
      throw new Error('SafeAreaProvider requires a native One host')
    return observeSafeArea(target.node, (event) => {
      const next = safeAreaMetrics(event)
      const isCurrentWindow =
        next.frame.x === 0 &&
        next.frame.y === 0 &&
        next.frame.width === currentWindowMetrics.frame.width &&
        next.frame.height === currentWindowMetrics.frame.height
      const isPriorWindow =
        next.frame.x === 0 &&
        next.frame.y === 0 &&
        next.frame.width === priorWindow.current.width &&
        next.frame.height === priorWindow.current.height
      if (isCurrentWindow) {
        if (!fullWindowRef.current) {
          fullWindowRef.current = true
          setFullWindow(true)
        }
        priorWindow.current = {
          width: currentWindowMetrics.frame.width,
          height: currentWindowMetrics.frame.height,
        }
      } else if (!isPriorWindow && next.frame.width > 0 && next.frame.height > 0) {
        if (fullWindowRef.current) {
          fullWindowRef.current = false
          setFullWindow(false)
        }
      }
      // new insets answer in the commit after the layout that produced them, as
      // viewSafeAreaInsetsDidChange does on iOS; a frame-only move stays interruptible
      const prior = delivered.current
      delivered.current = next.insets
      if (!prior || safeAreaEdges.some((edge) => prior[edge] !== next.insets[edge])) {
        runWithDiscreteEventPriority(() => update(next), false)
        return
      }
      startTransition(() => update(next))
    })
  }, [ref, update])
  const currentFrame = frameStore.get()
  const matchesWindow =
    currentFrame.width === windowMetrics.frame.width &&
    currentFrame.height === windowMetrics.frame.height
  // keep full-window providers tear-free with useWindowSize() during rotation/posture changes
  return {
    metrics: fullWindow && !matchesWindow ? windowMetrics : observed,
    frameStore,
  }
}

export function SafeAreaRoot({ children }: { children: ReactNode }) {
  const instance = useRef<PeachInstance>(null)
  const { metrics, frameStore } = useObservedSafeArea({}, instance)
  return (
    <Box ref={instance} style={fill} observe={Observe.frame}>
      <SafeAreaMetricsProvider metrics={metrics} frameStore={frameStore}>
        {children}
      </SafeAreaMetricsProvider>
    </Box>
  )
}

export function SafeAreaProvider({
  children,
  initialMetrics,
  initialSafeAreaInsets,
  style,
  pointerEvents,
}: SafeAreaInitialProps & {
  children: ReactNode
  style?: CSSProperties
  pointerEvents?: CSSProperties['pointerEvents']
}) {
  const ref = useRef<HTMLDivElement>(null)
  const { metrics, frameStore } = useObservedSafeArea(
    { initialMetrics, initialSafeAreaInsets },
    ref,
  )
  return (
    <div
      ref={ref}
      style={{
        display: 'flex',
        flexDirection: 'column',
        flex: 1,
        minWidth: 0,
        minHeight: 0,
        ...style,
        pointerEvents: pointerEvents ?? style?.pointerEvents,
      }}
    >
      <SafeAreaMetricsProvider metrics={metrics} frameStore={frameStore}>
        {children}
      </SafeAreaMetricsProvider>
    </div>
  )
}
