import { createContext, use, useMemo, type ReactElement } from 'react'
import { SkinContext } from '../skin/context'
import { useCheckable } from './checkable'
import {
  hasCustomParts,
  hasSkinRole,
  renderPart,
  stateAttributes,
  type PartProps,
} from './parts'
import { systemControls } from './systemControls'
import type { SwitchRootProps, SwitchState } from './switchTypes'

// web: a button with the switch role, as Base UI and Tamagui draw it, so the
// Thumb is a styleable part; a hidden checkbox carries it into forms. a
// wrapping `label`, or one pointing at the Root's id, labels and toggles it.

export type {
  SwitchCheckedChangeDetails,
  SwitchCheckedChangeReason,
  SwitchRootProps,
  SwitchState,
} from './switchTypes'

const SwitchContext = createContext<SwitchState | null>(null)

export function Root({
  checked,
  defaultChecked = false,
  onCheckedChange,
  disabled = false,
  readOnly = false,
  required = false,
  name,
  value,
  uncheckedValue,
  form,
  children,
  ...props
}: SwitchRootProps): ReactElement {
  const skin = use(SkinContext)
  const checkable = useCheckable('switch', {
    id: props.id,
    checked,
    defaultChecked,
    indeterminate: false,
    onCheckedChange,
    disabled,
    readOnly,
    required,
    name,
    value,
    uncheckedValue,
    form,
  })
  const state = useMemo<SwitchState>(
    () => ({
      checked: checkable.checked,
      disabled: checkable.disabled,
      readOnly,
      required,
    }),
    [checkable.checked, checkable.disabled, readOnly, required],
  )
  const NativeSwitch = systemControls.Switch
  const native =
    NativeSwitch &&
    !props.render &&
    !hasSkinRole(children, skin, props.skin ?? 'switch') &&
    !hasCustomParts(children, [Thumb])
  return (
    <SwitchContext value={state}>
      {renderPart(
        'button',
        state,
        {
          ...checkable.own,
          ...(native && { style: { background: 'transparent', border: 0, padding: 0 } }),
          children: native ? (
            <NativeSwitch
              checked={state.checked}
              disabled={state.disabled || readOnly}
              label={props['aria-label'] ?? checkable.label}
              press={checkable.press}
            />
          ) : (
            children
          ),
        },
        props,
        'switch',
      )}
      {checkable.inputs}
    </SwitchContext>
  )
}

export function Thumb(props: PartProps<SwitchState>): ReactElement {
  const state = use(SwitchContext)
  if (!state) throw new Error('Switch.Thumb must be inside Switch.Root')
  return renderPart(
    'span',
    state,
    stateAttributes({
      checked: state.checked,
      unchecked: !state.checked,
      disabled: state.disabled,
      readonly: state.readOnly,
    }),
    props,
    'switch.thumb',
  )
}
