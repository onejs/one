import type { ChangeDetails } from './primitives/changeDetails'

export type CheckboxCheckedChangeReason = 'press' | 'form-reset'
export type CheckboxCheckedChangeDetails = ChangeDetails<CheckboxCheckedChangeReason>

export type CheckboxState = {
  checked: boolean
  indeterminate: boolean
  disabled: boolean
  readOnly: boolean
  required: boolean
}

// the props both halves take, as Base UI's Checkbox; the form props have no
// iOS counterpart
export type CheckboxOwnProps = {
  checked?: boolean
  defaultChecked?: boolean
  onCheckedChange?: (checked: boolean, details: CheckboxCheckedChangeDetails) => void
  // neither checked nor unchecked, as a parent of a partly checked list; a
  // press checks it
  indeterminate?: boolean
  disabled?: boolean
  readOnly?: boolean
  required?: boolean
  name?: string
  // submitted while checked; the input's own "on" otherwise
  value?: string
  // submitted while unchecked; nothing is submitted otherwise
  uncheckedValue?: string
  form?: string
}

// the Indicator stays in the tree while unchecked, for an exit the app animates
export type CheckboxIndicatorOwnProps = { keepMounted?: boolean }
