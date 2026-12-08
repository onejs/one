import { createContext, use, useId, useMemo, useState, type ReactElement } from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'
import { changeDetails } from './primitives/changeDetails'
import { useCollapsePanel, useControlledPanel } from './primitives/collapse'
import type {
  CollapsiblePanelOwnProps,
  CollapsiblePanelState,
  CollapsibleRootOwnProps,
  CollapsibleState,
} from './collapsibleTypes'

// Base UI's Collapsible, the disclosure pattern. the Trigger is a button
// that expands the Panel it controls. a closed Panel is `hidden`, and the app's
// css animates it, as on Accordion.

export type {
  CollapsibleOpenChangeDetails,
  CollapsibleOpenChangeReason,
  CollapsiblePanelState,
  CollapsibleState,
} from './collapsibleTypes'

export type CollapsibleRootProps = Omit<
  PartProps<CollapsibleState>,
  keyof CollapsibleRootOwnProps
> &
  CollapsibleRootOwnProps
export type CollapsiblePanelProps = Omit<
  PartProps<CollapsiblePanelState>,
  keyof CollapsiblePanelOwnProps
> &
  CollapsiblePanelOwnProps

type ContextValue = {
  state: CollapsibleState
  panelId: string
  // the rendered panel's id, which the trigger controls
  controls: string | undefined
  setControls: (id: string | undefined) => void
  setOpen: (open: boolean, event: Event) => void
}

const Context = createContext<ContextValue | null>(null)

function useCollapsible(part: string) {
  const context = use(Context)
  if (!context) throw new Error(`Collapsible.${part} must be inside Collapsible.Root`)
  return context
}

export function Root({
  open: openProp,
  defaultOpen = false,
  onOpenChange,
  disabled = false,
  ...props
}: CollapsibleRootProps): ReactElement {
  const [inner, setInner] = useState(defaultOpen)
  const open = openProp ?? inner
  const panelId = useId()
  const [controls, setControls] = useState<string>()
  const context = useMemo<ContextValue>(
    () => ({
      state: { open, disabled },
      panelId,
      controls,
      setControls,
      setOpen: (next, event) => {
        const details = changeDetails('trigger-press', event)
        onOpenChange?.(next, details)
        if (!details.canceled) setInner(next)
      },
    }),
    [open, disabled, panelId, controls, onOpenChange],
  )
  return (
    <Context value={context}>
      {renderPart(
        'div',
        context.state,
        stateAttributes({ open, closed: !open, disabled }),
        props,
        'collapsible',
      )}
    </Context>
  )
}

export function Trigger(props: PartProps<CollapsibleState>): ReactElement {
  const { state, controls, setOpen } = useCollapsible('Trigger')
  return renderPart(
    'button',
    state,
    {
      ...stateAttributes({ panelOpen: state.open, disabled: state.disabled }),
      type: 'button',
      'aria-expanded': state.open,
      'aria-controls': controls,
      disabled: state.disabled,
      onClick: (event) => setOpen(!state.open, event.nativeEvent),
    },
    props,
    'collapsible.trigger',
  )
}

export function Panel({
  keepMounted = false,
  id,
  ...props
}: CollapsiblePanelProps): ReactElement | null {
  const { state: root, panelId: generated, setControls } = useCollapsible('Panel')
  const panelId = id ?? generated
  const { element, shown } = useCollapsePanel(root.open)
  useControlledPanel(shown || keepMounted, panelId, setControls)
  if (!shown && !keepMounted) return null
  const state: CollapsiblePanelState = root
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({
        open: root.open,
        closed: !root.open,
        disabled: root.disabled,
      }),
      ref: element,
      id: panelId,
      hidden: !root.open,
    },
    props,
    'collapsible.panel',
  )
}
