import {
  createContext,
  use,
  useLayoutEffect,
  useMemo,
  useState,
  type ReactElement,
  type ReactNode,
} from 'react'
import { renderPart, stateAttributes, textOf, type PartProps } from './parts'
import { changeDetails } from './primitives/changeDetails'
import {
  outOfView,
  usePartRegistry,
  useRegisteredPart,
  useRegistryValues,
  type PartRegistry,
} from './primitives/nativeParts'
import type {
  TabsListProps,
  TabsOrientation,
  TabsPanelProps,
  TabsRootProps,
  TabsState,
  TabsTabProps,
  TabsValueChangeReason,
} from './tabsTypes'

export type {
  TabsListProps,
  TabsOrientation,
  TabsPanelProps,
  TabsPanelState,
  TabsRootProps,
  TabsState,
  TabsTabProps,
  TabsTabState,
  TabsValueChangeDetails,
  TabsValueChangeReason,
} from './tabsTypes'

type TabsContextValue = {
  value: string | undefined
  orientation: TabsOrientation
  select: (value: string, reason: TabsValueChangeReason) => void
  claim: (value: string) => void
}

const TabsContext = createContext<TabsContextValue | null>(null)

function useTabs(part: string) {
  const tabs = use(TabsContext)
  if (!tabs) throw new Error(`Tabs.${part} must be inside Tabs.Root`)
  return tabs
}

export function Root({
  value: valueProp,
  defaultValue,
  onValueChange,
  orientation = 'horizontal',
  ...props
}: TabsRootProps): ReactElement {
  const [inner, setInner] = useState(defaultValue)
  const value = valueProp ?? inner
  const controlled = valueProp !== undefined
  const context = useMemo<TabsContextValue>(
    () => ({
      value,
      orientation,
      select: (next, reason) => {
        if (next === value) return
        const details = changeDetails(reason)
        onValueChange?.(next, details)
        if (!details.canceled) setInner(next)
      },
      claim: (next) => {
        if (!controlled) setInner((current) => current ?? next)
      },
    }),
    [value, orientation, onValueChange, controlled],
  )
  return (
    <TabsContext value={context}>
      {renderPart(
        'div',
        { orientation },
        stateAttributes({ orientation }),
        props,
        'tabs',
      )}
    </TabsContext>
  )
}

type Segment = { value: string; title: string; disabled: boolean }

const ListRegistryContext = createContext<PartRegistry<Segment> | null>(null)

function segmentEqual(a: Segment, b: Segment) {
  return a.value === b.value && a.title === b.title && a.disabled === b.disabled
}

export function NativeList({
  renderSegments,
  activateOnFocus: _activateOnFocus,
  loopFocus: _loopFocus,
  children,
  ...props
}: TabsListProps & {
  renderSegments: (
    segments: readonly Segment[],
    value: string | undefined,
    label: string | undefined,
    select: (value: string) => void,
  ) => ReactNode
}): ReactElement {
  const tabs = useTabs('List')
  const registry = usePartRegistry<Segment>()
  const segments = useRegistryValues(registry)
  const first = segments.find((segment) => !segment.disabled)?.value
  const { claim, orientation } = tabs
  useLayoutEffect(() => {
    if (first !== undefined) claim(first)
  }, [claim, first])
  return renderPart(
    'div',
    { orientation },
    {
      ...stateAttributes({ orientation }),
      children: (
        <>
          <div style={outOfView} aria-hidden>
            <ListRegistryContext value={registry}>{children}</ListRegistryContext>
          </div>
          {renderSegments(segments, tabs.value ?? first, props['aria-label'], (value) =>
            tabs.select(value, 'tab-press'),
          )}
        </>
      ),
    },
    props,
    'tabs.list',
  )
}

// registers with List; the system draws the segment
export function Tab({ value, disabled = false, children }: TabsTabProps) {
  const registry = use(ListRegistryContext)
  useRegisteredPart(
    registry,
    { value, title: textOf(children).trim(), disabled },
    segmentEqual,
  )
  return null
}

// the system draws the selected segment
export function Indicator(_: PartProps<TabsState>) {
  return null
}

export function Panel({ value, keepMounted = false, ...props }: TabsPanelProps) {
  const tabs = useTabs('Panel')
  const hidden = tabs.value !== value
  const { orientation } = tabs
  if (hidden && !keepMounted) return null
  return renderPart(
    'div',
    { hidden, orientation },
    { ...stateAttributes({ hidden, orientation }), role: 'tabpanel', hidden },
    props,
    'tabs.panel',
  )
}
