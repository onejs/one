import { createContext, use, useId, useMemo, useState, type ReactElement } from 'react'
import { Toggle as IOSToggle } from '../platform/generated/Controls.native'
import { SkinContext } from '../skin/context'
import {
  controlAttributes,
  hasSkinRole,
  renderPart,
  stateAttributes,
  textOf,
} from './parts'
import { changeDetails, type ChangeDetails } from './primitives/changeDetails'
import type {
  ToggleChangeReason,
  ToggleGroupProps,
  ToggleGroupState,
  ToggleProps,
  ToggleState,
} from './toggleTypes'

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
  const generated = useId()
  const value = valueProp ?? generated
  const [inner, setInner] = useState(defaultPressed)
  const pressed = group ? group.state.value.includes(value) : (pressedProp ?? inner)
  const disabled = disabledProp || (group?.state.disabled ?? false)
  const state: ToggleState = { pressed, disabled }
  const attributes = stateAttributes({ pressed, disabled })
  const change = (next: boolean, event?: Event) => {
    if (next === pressed) return
    const details = changeDetails<ToggleChangeReason>('press', event)
    onPressedChange?.(next, details)
    if (details.canceled) return
    if (group) group.toggle(value, next, details)
    else setInner(next)
  }
  if (hasSkinRole(null, skin, props.skin ?? 'toggle'))
    return renderPart(
      'button',
      state,
      {
        ...attributes,
        type: 'button',
        'aria-pressed': pressed,
        disabled,
        onClick: (event) => change(!pressed, event.nativeEvent),
      },
      { ...props, children },
    )
  const label = props['aria-label']
  return renderPart(
    'div',
    state,
    {
      ...controlAttributes,
      ...attributes,
      children: (
        <IOSToggle
          isOn={pressed}
          onIsOnChange={change}
          label={textOf(children) || label}
          accessibilityLabel={label}
          swiftStyle={{ toggleStyle: 'button', disabled: disabled || undefined }}
        />
      ),
    },
    props,
  )
}

export function ToggleGroup({
  value: valueProp,
  defaultValue = [],
  onValueChange,
  multiple = false,
  disabled = false,
  orientation = 'horizontal',
  loopFocus: _loopFocus,
  ...props
}: ToggleGroupProps): ReactElement {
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
      {renderPart(
        'div',
        context.state,
        { ...stateAttributes({ disabled, multiple, orientation }), role: 'group' },
        props,
      )}
    </GroupContext>
  )
}
