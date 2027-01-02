import {
  createContext,
  forwardRef,
  useContext,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react'
import { nativeRef } from '../native/ref'
import { Box, type PeachInstance } from '../web/react-client'
import { BarAppearanceContext } from './bar-appearance'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from './native-container'
import { NativeSafeAreaProviderHost as NativeSafeAreaProvider } from './native-safe-area'
import { nativeSheetRecord } from './sheet-record'
import { TabBarHeightContext } from './stack-header-contexts'
import type { ColorValue, ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { ContainerRecord } from './container-record'

type NativeColorValue = ColorValue | (symbol & { __NativeColorValue__: string })
type NativeEvent<T> = (event: { nativeEvent: T }) => void
export type NativeSheetProps = ViewProps & {
  isPresented: boolean
  acknowledgedEvent: number
  revision: number
  detents: readonly { type: string; value: number }[]
  selectedDetentType: string
  selectedDetentValue: number
  acknowledgedDetentEvent: number
  detentRevision: number
  interactiveDismissDisabled: boolean
  presentationDragIndicator: string
  presentationBackground?: NativeColorValue
  presentationCornerRadius?: number
  presentationBackgroundInteraction: string
  presentationBackgroundInteractionDetentType: string
  presentationBackgroundInteractionDetentValue: number
  presentationContentInteraction: string
  presentationSizing: string
  presentation: string
  colorScheme: string
  onNativeSheetIsPresentedChange?: NativeEvent<{
    isPresented: boolean
    eventCount: number
    revision: number
  }>
  onNativeSheetDismiss?: NativeEvent<{ revision: number }>
  onNativeSheetDetentChange?: NativeEvent<{
    type: string
    value: number
    eventCount: number
    revision: number
  }>
}
const Content = createContext<{
  measured?: (height: number) => void
} | null>(null)

export const NativeSheet = forwardRef<PeachInstance, NativeSheetProps>(
  function NativeSheet(props, ref) {
    const controller = useRef<{ send(record: ContainerRecord): void }>(null)
    const { processColor } = useContext(BarAppearanceContext)
    const instance = useRef<PeachInstance>(null)
    const [measuredHeight, setMeasuredHeight] = useState(0)
    const measuresContent =
      props.presentationSizing === 'fitted' ||
      props.presentationSizing === 'fitToContents'
    const content = useMemo(
      () => ({
        measured: measuresContent
          ? (height: number) =>
              setMeasuredHeight((previous) =>
                (height === 0) !== (previous === 0) || Math.abs(height - previous) >= 0.5
                  ? height
                  : previous,
              )
          : undefined,
      }),
      [measuresContent],
    )
    const {
      children,
      style,
      onNativeSheetIsPresentedChange,
      onNativeSheetDismiss,
      onNativeSheetDetentChange,
    } = props
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      controller.current!.send(
        nativeSheetRecord({
          ...props,
          presentationBackground: processColor(props.presentationBackground),
          measuredHeight: measuresContent ? measuredHeight : 0,
        }),
      )
    })
    const onEvent = ({ event, payload }: ContainerEvent) => {
      const { revision, eventCount, isPresented, type, value } = payload
      if (event === 'dismiss' && typeof revision === 'number') {
        onNativeSheetDismiss?.({ nativeEvent: { revision } })
      } else if (typeof revision === 'number' && typeof eventCount === 'number') {
        if (event === 'presentedChange' && typeof isPresented === 'boolean') {
          onNativeSheetIsPresentedChange?.({
            nativeEvent: { isPresented, eventCount, revision },
          })
        } else if (
          event === 'detentChange' &&
          typeof type === 'string' &&
          typeof value === 'number'
        ) {
          onNativeSheetDetentChange?.({
            nativeEvent: { type, value, eventCount, revision },
          })
        }
      }
    }
    return (
      <NativeContainer
        ref={instance}
        controller={controller}
        kind="sheet"
        style={[style, { pointerEvents: props.isPresented ? 'auto' : 'none' }]}
        onEvent={onEvent}
      >
        <Content value={content}>{children}</Content>
      </NativeContainer>
    )
  },
)

const CONTENT_FILL = {
  position: 'absolute',
  top: 0,
  right: 0,
  bottom: 0,
  left: 0,
  display: 'flex',
  flexDirection: 'column',
} as const

export const NativeSheetContent = forwardRef<PeachInstance, ViewProps>(
  function NativeSheetContent(props, ref) {
    const content = useContext(Content)
    if (!content) throw new Error('sheet content requires a sheet')
    const { measured } = content
    const children = useRef<PeachInstance>(null)
    const measure =
      measured &&
      (() => {
        const host = children.current
        if (!host) return
        measured(
          Math.max(
            0,
            ...host.mounted
              .filter((child) => !child.placedPortalTarget)
              .map((child) => {
                const frame = host.container.core.nodeFrame(child.node)
                return frame.y + frame.height
              }),
          ),
        )
      })
    useLayoutEffect(() => measure?.())
    return (
      <NativeSafeAreaProvider
        {...props}
        ref={ref}
        style={[
          props.style,
          {
            position: 'absolute',
            top: 0,
            // keep positioned css children inside the view swiftui moves.
            zIndex: 1,
          },
        ]}
      >
        {/* sized like the sheet: the system reports no safe area inside a box without one. */}
        <div style={{ ...CONTENT_FILL, pointerEvents: 'auto' }}>
          <Box
            ref={children}
            rnStyle={{ flex: 1 }}
            onFrame={measure}
            onChildFrame={measure}
          >
            <TabBarHeightContext value={0}>{props.children}</TabBarHeightContext>
          </Box>
        </div>
      </NativeSafeAreaProvider>
    )
  },
)
