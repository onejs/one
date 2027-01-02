import {
  createContext,
  forwardRef,
  useContext,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
} from 'react'
import { registerCommands } from '../native/commands'
import { nativeRef } from '../native/ref'
import { ContainerKind, ContainerRecord } from './container-record'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from './native-container'
import { NativeSafeAreaProviderHost as NativeSafeAreaProvider } from './native-safe-area'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'
import type { SplitHostProps, SplitScreenProps } from 'react-native-screens/experimental'

type Handler = (event: { nativeEvent: Record<string, unknown> }) => void
type HostEvents =
  | 'onCollapse'
  | 'onExpand'
  | 'onDisplayModeWillChange'
  | 'onInspectorHide'
type ScreenEvents = 'onWillAppear' | 'onDidAppear' | 'onWillDisappear' | 'onDidDisappear'
type Host = Omit<SplitHostProps, HostEvents | 'ref' | 'style'> &
  Pick<ViewProps, 'style'> &
  Partial<Record<HostEvents, Handler>>
type Screen = Omit<SplitScreenProps, ScreenEvents> &
  Partial<Record<ScreenEvents, Handler>> & {
    columnType?: 'column' | 'inspector'
    insetToHorizontalSafeArea?: boolean
  }
type Column = {
  type: NonNullable<Screen['columnType']>
  insetToHorizontalSafeArea: boolean
  receive(event: ContainerEvent): void
}
const Split = createContext<{ columns: Map<string, Column>; changed(): void } | null>(
  null,
)
const hostEvents: ReadonlySet<string> = new Set<HostEvents>([
  'onCollapse',
  'onExpand',
  'onDisplayModeWillChange',
  'onInspectorHide',
])
const screenEvents: ReadonlySet<string> = new Set<ScreenEvents>([
  'onWillAppear',
  'onDidAppear',
  'onWillDisappear',
  'onDidDisappear',
])

const SPLIT_METRICS = [
  'minimumPrimaryColumnWidth',
  'maximumPrimaryColumnWidth',
  'preferredPrimaryColumnWidthOrFraction',
  'minimumSupplementaryColumnWidth',
  'maximumSupplementaryColumnWidth',
  'preferredSupplementaryColumnWidthOrFraction',
  'minimumSecondaryColumnWidth',
  'preferredSecondaryColumnWidthOrFraction',
  'minimumInspectorColumnWidth',
  'maximumInspectorColumnWidth',
  'preferredInspectorColumnWidthOrFraction',
] as const
const COLOR_SCHEMES = ['inherit', 'light', 'dark'] as const
const BUTTON_VISIBILITIES = ['automatic', 'never', 'always'] as const
const ORIENTATIONS = [
  'inherit',
  'all',
  'allButUpsideDown',
  'portrait',
  'portraitUp',
  'portraitDown',
  'landscape',
  'landscapeLeft',
  'landscapeRight',
] as const
export const DISPLAY_MODES = [
  'automatic',
  'secondaryOnly',
  'oneBesideSecondary',
  'oneOverSecondary',
  'twoBesideSecondary',
  'twoOverSecondary',
  'twoDisplaceSecondary',
] as const
const SPLIT_BEHAVIORS = ['automatic', 'tile', 'overlay', 'displace'] as const
const PRIMARY_EDGES = ['leading', 'trailing'] as const
const COLUMNS = ['none', 'primary', 'supplementary', 'secondary'] as const

// native/core/containers/split_view_record.h reads these in this order
function writeSplitView(
  out: ContainerRecord,
  host: Omit<Host, 'children' | 'style'>,
  request: { id: number; column: (typeof COLUMNS)[number] } | undefined,
  columns: Map<string, Column>,
) {
  for (const metric of SPLIT_METRICS) out.optionalNumber(host.columnMetrics?.[metric])
  out
    .choice(COLOR_SCHEMES, host.colorScheme)
    .choice(BUTTON_VISIBILITIES, host.displayModeButtonVisibility)
    .choice(ORIENTATIONS, host.orientation)
    .choice(DISPLAY_MODES, host.preferredDisplayMode)
    .choice(SPLIT_BEHAVIORS, host.preferredSplitBehavior)
    .choice(PRIMARY_EDGES, host.primaryEdge)
    .flag(host.presentsWithGesture ?? true)
    .flag(host.primaryBackgroundStyle === 'none')
    .flag(host.showInspector)
    .flag(host.showSecondaryToggleButton)
    .choice(COLUMNS, host.topColumnForCollapsing)
    .number(request?.id ?? 0)
    .choice(COLUMNS, request?.column)
    .count(columns.size)
  for (const [key, column] of columns)
    out
      .number(Number(key))
      .flag(column.type === 'inspector')
      .flag(column.insetToHorizontalSafeArea)
}

export const RNSSplitHost = forwardRef<PeachInstance, Host>(function RNSSplitHost(
  { children, style, ...props },
  ref,
) {
  const active = useRef(false)
  const instance = useRef<PeachInstance>(null)
  const controller = useRef<{ send(record: ContainerRecord): void }>(null)
  const [request, setRequest] = useState<{
    id: number
    column: (typeof COLUMNS)[number]
  }>()
  const latest = useRef({ props, request })
  const [registry] = useState(() => {
    const columns = new Map<string, Column>()
    return {
      columns,
      changed() {
        if (!active.current || columns.size === 0) return
        const { props, request } = latest.current
        const record = new ContainerRecord(ContainerKind.splitView)
        writeSplitView(record, props, request, columns)
        controller.current?.send(record)
      },
    }
  })
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(
    () =>
      registerCommands(instance.current!.node, {
        showColumn(column) {
          if (
            column !== 'primary' &&
            column !== 'supplementary' &&
            column !== 'secondary'
          )
            throw new Error('invalid split view column')
          setRequest((previous) => ({ id: (previous?.id ?? 0) + 1, column }))
        },
      }),
    [],
  )
  useLayoutEffect(() => {
    active.current = true
    return () => {
      active.current = false
    }
  }, [])
  useLayoutEffect(() => {
    latest.current = { props, request }
    registry.changed()
  })
  return (
    <Split value={registry}>
      <NativeContainer
        ref={instance}
        kind="splitView"
        controller={controller}
        style={style}
        onEvent={({ event, payload }) => {
          if (typeof payload.column === 'string')
            registry.columns.get(payload.column)?.receive({ event, payload })
          if (isHostEvent(event)) props[event]?.({ nativeEvent: payload })
        }}
      >
        {children}
      </NativeContainer>
    </Split>
  )
})

function isHostEvent(event: string): event is HostEvents {
  return hostEvents.has(event)
}

function isScreenEvent(event: string): event is ScreenEvents {
  return screenEvents.has(event)
}

export const RNSSplitScreen = forwardRef<PeachInstance, Screen>(function RNSSplitScreen(
  { children, style, columnType = 'column', insetToHorizontalSafeArea = false, ...props },
  ref,
) {
  const registry = useContext(Split)
  if (!registry) throw new Error('RNSSplitScreen requires RNSSplitHost')
  const instance = useRef<PeachInstance>(null)
  const latest = useRef(props)
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    latest.current = props
  })
  useLayoutEffect(() => {
    const key = String(instance.current!.node)
    registry.columns.set(key, {
      type: columnType,
      insetToHorizontalSafeArea,
      receive({ event }) {
        if (isScreenEvent(event)) latest.current[event]?.({ nativeEvent: {} })
      },
    })
    registry.changed()
    return () => {
      registry.columns.delete(key)
      registry.changed()
    }
  }, [registry, columnType, insetToHorizontalSafeArea])
  return (
    <NativeSafeAreaProvider
      ref={instance}
      // the split view places the column natively once uikit lays it out
      style={[style, { position: 'absolute' }]}
    >
      {children}
    </NativeSafeAreaProvider>
  )
})
