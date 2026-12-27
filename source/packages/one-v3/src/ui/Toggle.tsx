import { createContext, use, useId, useMemo, useState, type ReactElement } from 'react'
import { SkinContext } from '../skin/context'
import { hasSkinRole, renderPart, stateAttributes } from './parts'
import { changeDetails, type ChangeDetails } from './primitives/changeDetails'
import { RovingContext, useRovingGroup, useRovingItem } from './primitives/roving'
import { systemControls } from './systemControls'
import { ToolbarContext } from './toolbarContext'
import type {
  ToggleChangeReason,
  ToggleGroupProps,
  ToggleGroupState,
  ToggleProps,
} from './toggleTypes'

// web: a button with aria-pressed, as Base UI's Toggle. a ToggleGroup is a
// group with one tab stop whose arrows rove between its toggles; inside a
// Toolbar its toggles join the toolbar's stop instead.

export type {
  ToggleChangeDetails,
  ToggleChangeReason,
  ToggleGroupProps,
  ToggleGroupState,
  ToggleProps,
  ToggleState,
} from './toggleTypes'

type GroupContextValue = {
  state: ToggleGroupState
  toggle: (
    value: string,
    pressed: boolean,
    details: ChangeDetails<ToggleChangeReason>,
  ) => void
}

const GroupContext = createContext<GroupContextValue | null>(null)

export function Toggle({
  value: valueProp,
  pressed: pressedProp,
  defaultPressed = false,
  onPressedChange,
  disabled: disabledProp = false,
  children,
  ...props
}: ToggleProps): ReactElement {
  const skin = use(SkinContext)
  const group = use(GroupContext)
  const roving = use(RovingContext)
  const generated = useId()
  const value = valueProp ?? generated
  const [inner, setInner] = useState(defaultPressed)
  const pressed = group ? group.state.value.includes(value) : (pressedProp ?? inner)
  // a disabled Toolbar or Toolbar.Group disables its toggles, which stay in its
  // tab order as its other items do
  const toolbar = use(ToolbarContext)
  const barDisabled = toolbar?.disabled ?? false
  const disabled = disabledProp || barDisabled || (group?.state.disabled ?? false)
  const inert = barDisabled && !disabledProp && !(group?.state.disabled ?? false)
  const item = useRovingItem(roving, { focusable: !disabled || inert, preferred: false })
  const state = useMemo(() => ({ pressed, disabled }), [pressed, disabled])
  const change = (next: boolean, event?: Event) => {
    if (disabled || next === pressed) return
    const details = changeDetails<ToggleChangeReason>('press', event)
    onPressedChange?.(next, details)
    if (details.canceled) return
    if (group) group.toggle(value, next, details)
    else setInner(next)
  }
  const NativeToggle = systemControls.Toggle
  const text =
    typeof children === 'string' || typeof children === 'number' ? String(children) : ''
  if (
    NativeToggle &&
    text &&
    (!roving || (group && !toolbar && !props.className && !props.style)) &&
    !props.render &&
    !props.onClick &&
    !hasSkinRole(children, skin, props.skin ?? 'toggle')
  ) {
    return renderPart(
      'div',
      state,
      { ...stateAttributes({ pressed, disabled }), ...(roving && item) },
      {
        ...props,
        children: (
          <NativeToggle
            pressed={pressed}
            disabled={disabled}
            label={props['aria-label']}
            text={text}
            change={change}
          />
        ),
      },
      'toggle',
    )
  }
  return renderPart(
    'button',
    state,
    {
      ...stateAttributes({ pressed, disabled }),
      ref: item.ref,
      type: 'button',
      'aria-pressed': pressed,
      'aria-disabled': inert || undefined,
      disabled: disabled && !inert,
      tabIndex: item.tabIndex,
      onFocus: item.onFocus,
      onClick: (event) => change(!pressed, event.nativeEvent),
    },
    { ...props, children },
    'toggle',
  )
}

export function ToggleGroup({
  value: valueProp,
  defaultValue = [],
  onValueChange,
  multiple = false,
  disabled = false,
  orientation = 'horizontal',
  loopFocus = true,
  ...props
}: ToggleGroupProps): ReactElement {
  const outer = use(RovingContext)
  const own = useRovingGroup({ orientation, loop: loopFocus, remember: true })
  const [inner, setInner] = useState(defaultValue)
  const value = valueProp ?? inner
  const context = useMemo<GroupContextValue>(
    () => ({
      state: { value, disabled, multiple, orientation },
      toggle: (item, pressed, details) => {
        const next = pressed
          ? multiple
            ? [...value, item]
            : [item]
          : value.filter((entry) => entry !== item)
        onValueChange?.(next, details)
        if (!details.canceled) setInner(next)
      },
    }),
    [value, disabled, multiple, orientation, onValueChange],
  )
  return (
    <GroupContext value={context}>
      <RovingContext value={outer ?? own}>
        {renderPart(
          'div',
          context.state,
          {
            ...stateAttributes({ disabled, multiple, orientation }),
            role: 'group',
            onKeyDown: outer ? undefined : own.onKeyDown,
          },
          props,
          'toggle-group',
        )}
      </RovingContext>
    </GroupContext>
  )
}
