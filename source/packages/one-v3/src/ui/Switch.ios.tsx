import { NativeToggle } from '@one/runtime/ios/native-toggle'
import { createContext, use, useState, type ReactElement } from 'react'
import { useControlled } from '../platform/controlled'
import { SkinContext } from '../skin/context'
import { FieldContext, useFieldControl } from './fieldContext'
import {
  controlAttributes,
  hasCustomParts,
  hasSkinRole,
  renderPart,
  stateAttributes,
  type PartProps,
} from './parts'
import { changeDetails } from './primitives/changeDetails'
import * as Parts from './Switch.tsx'
import type {
  SwitchCheckedChangeDetails,
  SwitchRootProps,
  SwitchState,
} from './switchTypes'

export type {
  SwitchCheckedChangeDetails,
  SwitchCheckedChangeReason,
  SwitchRootProps,
  SwitchState,
} from './switchTypes'

const SystemSwitchContext = createContext(false)

export function Root(props: SwitchRootProps): ReactElement {
  const skin = use(SkinContext)
  const [inner, setInner] = useState(props.defaultChecked ?? false)
  const checked = props.checked ?? inner
  const change = (next: boolean, details: SwitchCheckedChangeDetails) => {
    props.onCheckedChange?.(next, details)
    if (!details.canceled) setInner(next)
  }
  if (
    props.render ||
    hasSkinRole(props.children, skin, props.skin ?? 'switch') ||
    hasCustomParts(props.children, [Thumb])
  )
    return <Parts.Root {...props} checked={checked} onCheckedChange={change} />
  return <SystemRoot {...props} checked={checked} onCheckedChange={change} />
}

function SystemRoot({
  checked: checkedProp = false,
  defaultChecked: _defaultChecked,
  onCheckedChange,
  disabled: disabledProp = false,
  readOnly = false,
  required = false,
  name,
  value: _value,
  uncheckedValue: _uncheckedValue,
  form: _form,
  children: _children,
  'aria-label': ariaLabel,
  ...props
}: SwitchRootProps): ReactElement {
  const field = use(FieldContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const checked = checkedProp
  // a toggle takes no focus, so a press on the Label does nothing
  useFieldControl(field, {
    id: undefined,
    name,
    value: checked,
    required,
    disabled: disabledProp,
    labelable: true,
    input: () => null,
    focus: () => false,
  })
  const state: SwitchState = { checked, disabled, readOnly, required }
  const native = useControlled(
    ({ value }: { value: boolean; revision: number; eventCount: number }) => {
      if (readOnly) return
      const details = changeDetails<'press' | 'form-reset'>('press')
      onCheckedChange?.(value, details)
      if (!details.canceled) field?.onChange(value)
    },
  )
  return (
    <SystemSwitchContext value={true}>
      {renderPart(
        'div',
        state,
        {
          ...controlAttributes,
          ...stateAttributes({
            checked,
            unchecked: !checked,
            disabled,
            readonly: readOnly,
            required,
          }),
          children: (
            <NativeToggle
              value={checked}
              acknowledged={native.acknowledgedEvent}
              revision={native.revision}
              onChange={(value, eventCount, revision) =>
                native.onNativeChange({ value, eventCount, revision })
              }
              label={ariaLabel ?? field?.labelText ?? ''}
              hidesLabel
              disabled={disabled}
              hint={field?.messageText}
            />
          ),
        },
        props,
      )}
    </SystemSwitchContext>
  )
}

export function Thumb(props: PartProps<SwitchState>) {
  return use(SystemSwitchContext) ? null : <Parts.Thumb {...props} />
}
