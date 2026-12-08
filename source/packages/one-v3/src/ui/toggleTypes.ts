import type { PartProps } from './parts'
import type { ChangeDetails } from './primitives/changeDetails'
import type { Orientation } from './primitives/roving'

export type ToggleChangeReason = 'press'
export type ToggleChangeDetails = ChangeDetails<ToggleChangeReason>

export type ToggleState = { pressed: boolean; disabled: boolean }
export type ToggleGroupState = {
  value: string[]
  disabled: boolean
  multiple: boolean
  orientation: Orientation
}

// the props both halves take, as Base UI's Toggle and ToggleGroup: a toggle
// alone keeps its own pressed state, one in a group is pressed while the
// group's value holds its own
type ToggleOwnProps = {
  // its key in a group's value; a generated one when omitted
  value?: string
  pressed?: boolean
  defaultPressed?: boolean
  onPressedChange?: (pressed: boolean, details: ToggleChangeDetails) => void
  disabled?: boolean
}

type ToggleGroupOwnProps = {
  value?: string[]
  defaultValue?: string[]
  onValueChange?: (value: string[], details: ToggleChangeDetails) => void
  // more than one toggle may be pressed at once
  multiple?: boolean
  disabled?: boolean
  orientation?: Orientation
  loopFocus?: boolean
}

export type ToggleProps = Omit<PartProps<ToggleState>, keyof ToggleOwnProps> &
  ToggleOwnProps
export type ToggleGroupProps = Omit<
  PartProps<ToggleGroupState>,
  keyof ToggleGroupOwnProps
> &
  ToggleGroupOwnProps
