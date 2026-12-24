import {
  observeSafeArea,
  safeAreaMetrics,
  windowSafeAreaMetrics,
} from '@one/runtime/native/safe-area-observer'
import { observeDeviceMetrics } from '@one/runtime/native/style-viewport'
import { style as coreStyle } from '@one/runtime/web/client'
import { Box, PeachInstance } from '@one/runtime/web/react-client'
import {
  useLayoutEffect,
  useRef,
  type ComponentPropsWithoutRef,
  type ReactNode,
  type RefObject,
} from 'react'
import {
  SafeAreaMetricsProvider,
  useSafeAreaMetrics,
  type SafeAreaInitialProps,
} from './safeArea'
import { SafeAreaView as ElementInsets } from './safeAreaWeb'
import type { ComponentProps } from 'react'

type DivProps = ComponentPropsWithoutRef<'div'>
const column = {
  display: 'flex',
  flexDirection: 'column',
  flex: 1,
  minWidth: 0,
  minHeight: 0,
} satisfies DivProps['style']
const fill = [coreStyle.number('flex', 1)]

export const initialWindowMetrics = windowSafeAreaMetrics()

function useDesktopSafeArea(initial: SafeAreaInitialProps, ref: RefObject<unknown>) {
  const { metrics, frameStore, update } = useSafeAreaMetrics(
    initial,
    initialWindowMetrics,
  )
  useLayoutEffect(() => {
    if (process.env.ONE_PLATFORM === 'linux' || process.env.ONE_PLATFORM === 'windows')
      return observeDeviceMetrics(({ safeArea, window }) =>
        update({
          insets: safeArea,
          frame: { x: 0, y: 0, width: window.width, height: window.height },
        }),
      )
    const target = ref.current
    if (!(target instanceof PeachInstance))
      throw new Error('SafeAreaProvider requires a native One element')
    return observeSafeArea(target.node, (event) => update(safeAreaMetrics(event)))
  }, [ref, update])
  return { metrics, frameStore }
}

// the window root is a native box: a lone element root lays out as an html body
export function SafeAreaRoot({ children }: { children: ReactNode }) {
  const ref = useRef<PeachInstance>(null)
  const { metrics, frameStore } = useDesktopSafeArea({}, ref)
  return (
    <Box ref={ref} style={fill}>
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
  ...props
}: SafeAreaInitialProps & DivProps) {
  const ref = useRef<HTMLDivElement>(null)
  const { metrics, frameStore } = useDesktopSafeArea(
    { initialMetrics, initialSafeAreaInsets },
    ref,
  )
  return (
    <div {...props} ref={ref} style={{ ...column, ...style }}>
      <SafeAreaMetricsProvider metrics={metrics} frameStore={frameStore}>
        {children}
      </SafeAreaMetricsProvider>
    </div>
  )
}

export function SafeAreaView({
  style,
  ...props
}: Omit<ComponentProps<typeof ElementInsets>, 'style'> & Pick<DivProps, 'style'>) {
  return <ElementInsets {...props} style={{ ...column, ...style }} />
}

export const SafeArea = Object.freeze({
  Provider: SafeAreaProvider,
  View: SafeAreaView,
  initialMetrics: initialWindowMetrics,
})
