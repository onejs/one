import {
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  type ReactNode,
  type RefAttributes,
} from 'react'
import { nativeRef } from '../native/ref'
import {
  observeSafeArea,
  safeAreaMetrics,
  type NativeInsetsEvent,
  type SafeAreaEvent,
} from '../native/safe-area-observer'
import {
  bindNumber,
  bindStyleValue,
  coreValue,
  flushBindings,
  type StyleBinding,
} from '../value/client'
import { Observe } from '../web/coreContract'
import { Box, type PeachInstance } from '../web/react-client'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type {} from '../native/hostCallContract'

export type { NativeInsetsEvent, SafeAreaEvent } from '../native/safe-area-observer'
type HostViewProps = {
  children?: ReactNode
  pointerEvents?: ViewProps['pointerEvents']
  style?: unknown
}
type SafeAreaViewProps = ViewProps & {
  // uikit can detach a presenter while its logical descendants remain on screen.
  preserveChildHitTesting?: boolean
}
type Props = SafeAreaViewProps & {
  onNativeInsetsChange?(event: NativeInsetsEvent): void
  styleBindings?: readonly StyleBinding[]
}

export const NativeSafeAreaProviderHost = forwardRef<
  PeachInstance,
  Omit<Props, keyof ViewProps> & HostViewProps
>(function NativeSafeAreaProvider(props, ref) {
  const instance = useRef<PeachInstance>(null)
  const rnStyle =
    props.pointerEvents === undefined
      ? props.style
      : [props.style, { pointerEvents: props.pointerEvents }]
  const detachPointerEvents = !props.preserveChildHitTesting
  const changed = useRef(props.onNativeInsetsChange)
  const notify = props.onNativeInsetsChange !== undefined
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    changed.current = props.onNativeInsetsChange
  })
  useLayoutEffect(
    () =>
      observeSafeArea(
        instance.current!.node,
        notify ? (event) => changed.current?.({ nativeEvent: event }) : undefined,
        detachPointerEvents
          ? (attached) => instance.current?.setWindowAttached(attached)
          : undefined,
      ),
    [notify, detachPointerEvents],
  )
  return (
    <Box
      ref={instance}
      observe={Observe.frame}
      rnStyle={rnStyle}
      styleBindings={props.styleBindings}
      detachPointerEvents={detachPointerEvents}
    >
      {props.children}
    </Box>
  )
})

export const NativeSafeAreaViewHost = forwardRef<PeachInstance, HostViewProps>(
  function NativeSafeAreaView(props, ref) {
    const instance = useRef<PeachInstance>(null)
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      const host = instance.current!,
        core = host.container.core
      const values = __peachCall('safeAreaValues', host.node)
      const releases = [
        bindStyleValue(
          core,
          host.node,
          bindNumber('paddingTop', coreValue(core, BigInt(values.top))),
        ),
        bindStyleValue(
          core,
          host.node,
          bindNumber('paddingRight', coreValue(core, BigInt(values.right))),
        ),
        bindStyleValue(
          core,
          host.node,
          bindNumber('paddingBottom', coreValue(core, BigInt(values.bottom))),
        ),
        bindStyleValue(
          core,
          host.node,
          bindNumber('paddingLeft', coreValue(core, BigInt(values.left))),
        ),
      ]
      flushBindings(core)
      return () => {
        for (const release of releases) release()
      }
    }, [])
    return <NativeSafeAreaProviderHost {...props} ref={instance} />
  },
)

const SafeAreaContextProviderHost = forwardRef<
  PeachInstance,
  HostViewProps & {
    preserveChildHitTesting?: boolean
    onInsetsChange?(event: SafeAreaEvent): void
  }
>(function SafeAreaContextProvider({ onInsetsChange, ...props }, ref) {
  return (
    <NativeSafeAreaProviderHost
      {...props}
      ref={ref}
      onNativeInsetsChange={({ nativeEvent }: NativeInsetsEvent) =>
        onInsetsChange?.({ nativeEvent: safeAreaMetrics(nativeEvent) })
      }
    />
  )
})

export const NativeSafeAreaProvider: (
  props: Props & RefAttributes<PeachInstance>,
) => ReactNode = NativeSafeAreaProviderHost
export const NativeSafeAreaView: (
  props: ViewProps & RefAttributes<PeachInstance>,
) => ReactNode = NativeSafeAreaViewHost
export const SafeAreaContextProvider: (
  props: SafeAreaViewProps & {
    onInsetsChange?(event: SafeAreaEvent): void
  } & RefAttributes<PeachInstance>,
) => ReactNode = SafeAreaContextProviderHost
