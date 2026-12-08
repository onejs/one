import { use, useMemo, type ReactElement, type SyntheticEvent } from 'react'
import { renderPart, stateAttributes, type ElementProps, type PartProps } from './parts'
import { RovingContext, useRovingGroup, useRovingItem } from './primitives/roving'
import { ToolbarContext } from './toolbarContext'
import type {
  ToolbarGroupOwnProps,
  ToolbarItemOwnProps,
  ToolbarItemState,
  ToolbarRootOwnProps,
  ToolbarState,
} from './toolbarTypes'

// Base UI's parts on the WAI-ARIA toolbar pattern, one tab stop for the
// whole bar with the arrows along its orientation roving between its items,
// remembering the last one. a text Input keeps the arrows while its caret can
// move. a disabled item stays focusable unless told otherwise, and then takes
// no press. a Toggle or ToggleGroup inside joins the bar's stop.

export type { ToolbarItemState, ToolbarState } from './toolbarTypes'

export type ToolbarRootProps = Omit<PartProps<ToolbarState>, keyof ToolbarRootOwnProps> &
  ToolbarRootOwnProps
export type ToolbarGroupProps = Omit<
  PartProps<ToolbarState>,
  keyof ToolbarGroupOwnProps
> &
  ToolbarGroupOwnProps
export type ToolbarButtonProps = Omit<
  PartProps<ToolbarItemState>,
  keyof ToolbarItemOwnProps
> &
  ToolbarItemOwnProps
export type ToolbarLinkProps = PartProps<ToolbarState>
export type ToolbarInputProps = ToolbarButtonProps
export type ToolbarSeparatorProps = PartProps<ToolbarState>

function useToolbar(part: string) {
  const toolbar = use(ToolbarContext)
  if (!toolbar) throw new Error(`Toolbar.${part} must be inside Toolbar.Root`)
  return toolbar
}

export function Root({
  orientation = 'horizontal',
  disabled = false,
  loopFocus = true,
  ...props
}: ToolbarRootProps): ReactElement {
  const group = useRovingGroup({ orientation, loop: loopFocus, remember: true })
  const state = useMemo(() => ({ disabled, orientation }), [disabled, orientation])
  return (
    <ToolbarContext value={state}>
      <RovingContext value={group}>
        {renderPart(
          'div',
          state,
          {
            ...stateAttributes({ disabled, orientation }),
            role: 'toolbar',
            'aria-orientation': orientation,
            onKeyDown: group.onKeyDown,
          },
          props,
          'toolbar',
        )}
      </RovingContext>
    </ToolbarContext>
  )
}

export function Group({ disabled = false, ...props }: ToolbarGroupProps): ReactElement {
  const toolbar = useToolbar('Group')
  const state = useMemo(
    () => ({ ...toolbar, disabled: toolbar.disabled || disabled }),
    [toolbar, disabled],
  )
  return (
    <ToolbarContext value={state}>
      {renderPart(
        'div',
        state,
        {
          ...stateAttributes({
            disabled: state.disabled,
            orientation: state.orientation,
          }),
          role: 'group',
        },
        props,
        'toolbar.group',
      )}
    </ToolbarContext>
  )
}

// an item's state and props: a disabled one that stays focusable is
// aria-disabled and drops the caller's press
function useItem(
  part: string,
  { disabled: disabledProp = false, focusableWhenDisabled = true }: ToolbarItemOwnProps,
) {
  const toolbar = useToolbar(part)
  const roving = use(RovingContext)
  const disabled = toolbar.disabled || disabledProp
  const focusable = !disabled || focusableWhenDisabled
  const item = useRovingItem(roving, { focusable, preferred: false })
  const state = useMemo(
    () => ({ disabled, orientation: toolbar.orientation, focusable }),
    [disabled, toolbar.orientation, focusable],
  )
  const inert = disabled && focusable
  const own: ElementProps = {
    ...stateAttributes({ disabled, orientation: toolbar.orientation, focusable }),
    ref: item.ref,
    tabIndex: item.tabIndex,
    onFocus: item.onFocus,
    'aria-disabled': inert || undefined,
    // a press on a disabled item that keeps focus goes nowhere: no link, no submit
    onClick: inert ? (event: SyntheticEvent) => event.preventDefault() : undefined,
  }
  return { state, own, inert }
}

// and reaches none of the caller's press handlers
function withoutPress<Props extends { onClick?: unknown; onClickCapture?: unknown }>(
  props: Props,
  inert: boolean,
) {
  if (!inert) return props
  const { onClick: _click, onClickCapture: _capture, ...rest } = props
  return rest
}

export function Button({
  disabled,
  focusableWhenDisabled,
  ...props
}: ToolbarButtonProps): ReactElement {
  const { state, own, inert } = useItem('Button', { disabled, focusableWhenDisabled })
  return renderPart(
    'button',
    state,
    { ...own, type: 'button', disabled: state.disabled && !state.focusable },
    withoutPress(props, inert),
    'toolbar.button',
  )
}

// a link in a disabled bar or group stays focusable and goes nowhere
export function Link(props: ToolbarLinkProps): ReactElement {
  const { own, inert } = useItem('Link', {})
  const toolbar = useToolbar('Link')
  return renderPart('a', toolbar, own, withoutPress(props, inert), 'toolbar.link')
}

export function Input({
  disabled,
  focusableWhenDisabled,
  ...props
}: ToolbarInputProps): ReactElement {
  const { state, own, inert } = useItem('Input', { disabled, focusableWhenDisabled })
  return renderPart(
    'input',
    state,
    {
      ...own,
      disabled: state.disabled && !state.focusable,
      readOnly: inert || undefined,
    },
    props,
    'toolbar.input',
  )
}

export function Separator(props: ToolbarSeparatorProps): ReactElement {
  const toolbar = useToolbar('Separator')
  // it divides along the bar, so it runs across it
  const orientation = toolbar.orientation === 'horizontal' ? 'vertical' : 'horizontal'
  return renderPart(
    'div',
    toolbar,
    {
      ...stateAttributes({ orientation }),
      role: 'separator',
      'aria-orientation': orientation,
    },
    props,
    'toolbar.separator',
  )
}
