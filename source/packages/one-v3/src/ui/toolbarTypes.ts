import type { Orientation } from './primitives/roving'

export type ToolbarState = { disabled: boolean; orientation: Orientation }
export type ToolbarItemState = ToolbarState & { focusable: boolean }

// the props both halves take, as Base UI's Toolbar
export type ToolbarRootOwnProps = {
  orientation?: Orientation
  disabled?: boolean
  loopFocus?: boolean
}

// a disabled item stays focusable by default, so keyboard users still find it
export type ToolbarItemOwnProps = {
  disabled?: boolean
  focusableWhenDisabled?: boolean
}

export type ToolbarGroupOwnProps = { disabled?: boolean }
