import type { PartProps } from './parts'
import type { ChangeDetails } from './primitives/changeDetails'

export type SwitchCheckedChangeReason = 'press' | 'form-reset'
export type SwitchCheckedChangeDetails = ChangeDetails<SwitchCheckedChangeReason>

export type SwitchState = {
  checked: boolean
  disabled: boolean
  readOnly: boolean
  required: boolean
}

// the props both halves take; the form props have no iOS counterpart
type SwitchOwnProps = {
  checked?: boolean
  defaultChecked?: boolean
  onCheckedChange?: (checked: boolean, details: SwitchCheckedChangeDetails) => void
  disabled?: boolean
  readOnly?: boolean
  required?: boolean
  name?: string
  // submitted while on; the input's own "on" otherwise
  value?: string
  // submitted while off; nothing is submitted otherwise
  uncheckedValue?: string
  form?: string
}

export type SwitchRootProps = Omit<
  PartProps<SwitchState>,
  keyof SwitchOwnProps | 'onChange'
> &
  SwitchOwnProps
