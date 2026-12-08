import {
  createContext,
  use,
  useId,
  useLayoutEffect,
  useMemo,
  useState,
  type ReactElement,
} from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'
import { changeDetails } from './primitives/changeDetails'
import { useCollapsePanel, useControlledPanel } from './primitives/collapse'
import { documentOrder, moveRovingFocus } from './primitives/roving'
import type {
  AccordionItemOwnProps,
  AccordionItemState,
  AccordionPanelOwnProps,
  AccordionPanelState,
  AccordionRootOwnProps,
  AccordionState,
} from './accordionTypes'

// Base UI's parts on the WAI-ARIA accordion pattern. each Trigger is a
// button in its heading that expands its Panel, a region it labels; every
// trigger stays in the tab order and the arrows along the orientation move
// between them. a closed Panel is `hidden`, and the app's css animates it; an
// unmounting panel leaves once that exit has finished.

export type {
  AccordionItemState,
  AccordionOrientation,
  AccordionPanelState,
  AccordionState,
  AccordionValueChangeDetails,
  AccordionValueChangeReason,
} from './accordionTypes'

export type AccordionRootProps = Omit<
  PartProps<AccordionState>,
  keyof AccordionRootOwnProps
> &
  AccordionRootOwnProps
export type AccordionItemProps = Omit<
  PartProps<AccordionItemState>,
  keyof AccordionItemOwnProps
> &
  AccordionItemOwnProps
export type AccordionHeaderProps = PartProps<AccordionItemState>
export type AccordionTriggerProps = PartProps<AccordionItemState>
export type AccordionPanelProps = PartProps<AccordionPanelState> & AccordionPanelOwnProps

type RootContextValue = {
  state: AccordionState
  keepMounted: boolean
  triggers: Map<HTMLElement, { disabled: boolean }>
  toggle: (
    value: string,
    open: boolean,
    event: Event,
    onOpenChange: AccordionItemOwnProps['onOpenChange'],
  ) => void
}

type ItemContextValue = {
  state: AccordionItemState
  defaultTriggerId: string
  triggerId: string
  setTriggerId: (id: string) => void
  panelId: string
  // the rendered panel's id, which the trigger controls
  controls: string | undefined
  setControls: (id: string | undefined) => void
  setOpen: (open: boolean, event: Event) => void
}

const RootContext = createContext<RootContextValue | null>(null)
const ItemContext = createContext<ItemContextValue | null>(null)

function useRoot(part: string) {
  const root = use(RootContext)
  if (!root) throw new Error(`Accordion.${part} must be inside Accordion.Root`)
  return root
}

function useItem(part: string) {
  const item = use(ItemContext)
  if (!item) throw new Error(`Accordion.${part} must be inside Accordion.Item`)
  return item
}

function itemAttributes(state: AccordionItemState) {
  return stateAttributes({
    open: state.open,
    closed: !state.open,
    disabled: state.disabled,
    orientation: state.orientation,
  })
}

export function Root({
  value: valueProp,
  defaultValue = [],
  onValueChange,
  multiple = false,
  disabled = false,
  orientation = 'vertical',
  loopFocus = true,
  keepMounted = false,
  ...props
}: AccordionRootProps): ReactElement {
  const [inner, setInner] = useState(defaultValue)
  const value = valueProp ?? inner
  const [triggers] = useState(() => new Map<HTMLElement, { disabled: boolean }>())
  const context = useMemo<RootContextValue>(
    () => ({
      state: { value, disabled, orientation },
      keepMounted,
      triggers,
      toggle: (item, open, event, onOpenChange) => {
        const next = open
          ? multiple
            ? [...value, item]
            : [item]
          : value.filter((entry) => entry !== item)
        const details = changeDetails('trigger-press', event)
        onOpenChange?.(open, details)
        if (details.canceled) return
        onValueChange?.(next, details)
        if (!details.canceled) setInner(next)
      },
    }),
    [value, disabled, orientation, keepMounted, triggers, multiple, onValueChange],
  )
  return (
    <RootContext value={context}>
      {renderPart(
        'div',
        context.state,
        {
          ...stateAttributes({ disabled, orientation }),
          onKeyDown: (event) => {
            const target = [...triggers.keys()].find(
              (element) => element === event.target,
            )
            if (!target) return
            const enabled = [...triggers]
              .filter(([, trigger]) => !trigger.disabled)
              .map(([element]) => element)
              .sort(documentOrder)
            moveRovingFocus(event, event.currentTarget, target, enabled, {
              orientation,
              loop: loopFocus,
            })
          },
        },
        props,
        'accordion',
      )}
    </RootContext>
  )
}

export function Item({
  value: valueProp,
  disabled: disabledProp = false,
  onOpenChange,
  ...props
}: AccordionItemProps): ReactElement {
  const root = useRoot('Item')
  const generated = useId()
  const value = valueProp ?? generated
  const open = root.state.value.includes(value)
  const disabled = root.state.disabled || disabledProp
  const { toggle } = root
  const [controls, setControls] = useState<string>()
  const defaultTriggerId = `${generated}-trigger`
  const [triggerId, setTriggerId] = useState(defaultTriggerId)
  const context = useMemo<ItemContextValue>(
    () => ({
      state: { ...root.state, open, disabled },
      defaultTriggerId,
      triggerId,
      setTriggerId,
      panelId: `${generated}-panel`,
      controls,
      setControls,
      setOpen: (next, event) => toggle(value, next, event, onOpenChange),
    }),
    [
      root.state,
      open,
      disabled,
      defaultTriggerId,
      triggerId,
      generated,
      controls,
      toggle,
      value,
      onOpenChange,
    ],
  )
  return (
    <ItemContext value={context}>
      {renderPart(
        'div',
        context.state,
        itemAttributes(context.state),
        props,
        'accordion.item',
      )}
    </ItemContext>
  )
}

export function Header(props: AccordionHeaderProps): ReactElement {
  const { state } = useItem('Header')
  return renderPart('h3', state, itemAttributes(state), props, 'accordion.header')
}

export function Trigger({ id, ...props }: AccordionTriggerProps): ReactElement {
  const { triggers } = useRoot('Trigger')
  const item = useItem('Trigger')
  const { state, defaultTriggerId, setTriggerId } = item
  const { open, disabled } = state
  const triggerId = id ?? defaultTriggerId
  useLayoutEffect(() => {
    setTriggerId(triggerId)
    return () => setTriggerId(defaultTriggerId)
  }, [triggerId, defaultTriggerId, setTriggerId])
  const ref = useMemo(
    () => (node: HTMLElement | null) => {
      if (!node) return
      triggers.set(node, { disabled })
      return () => {
        triggers.delete(node)
      }
    },
    [triggers, disabled],
  )
  return renderPart(
    'button',
    state,
    {
      ...stateAttributes({ panelOpen: open, disabled, orientation: state.orientation }),
      ref,
      type: 'button',
      id: triggerId,
      'aria-expanded': open,
      'aria-controls': item.controls,
      disabled,
      onClick: (event) => item.setOpen(!open, event.nativeEvent),
    },
    props,
    'accordion.trigger',
  )
}

export function Panel({
  keepMounted: keepMountedProp,
  id,
  ...props
}: AccordionPanelProps): ReactElement | null {
  const root = useRoot('Panel')
  const item = useItem('Panel')
  const keepMounted = keepMountedProp ?? root.keepMounted
  const { open } = item.state
  const { element, shown } = useCollapsePanel(open)
  const panelId = id ?? item.panelId
  useControlledPanel(shown || keepMounted, panelId, item.setControls)
  if (!shown && !keepMounted) return null
  const state: AccordionPanelState = item.state
  return renderPart(
    'div',
    state,
    {
      ...itemAttributes(item.state),
      ref: element,
      id: panelId,
      role: 'region',
      'aria-labelledby': item.triggerId,
      hidden: !open,
    },
    props,
    'accordion.panel',
  )
}
