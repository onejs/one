import type { PartProps } from './parts'
import type { ChangeDetails } from './primitives/changeDetails'
import type { PopupAlign, PopupPresentation, PopupSide } from './primitives/popover'
import type { ReactNode, Ref } from 'react'

export type SelectOpenChangeReason =
  | 'trigger-press'
  | 'item-press'
  | 'outside-press'
  | 'escape-key'
  | 'focus-out'
  | 'cancel-open'
  | 'window-resize'
  | 'imperative-action'
export type SelectValueChangeReason =
  | 'item-press'
  | 'typeahead'
  | 'autofill'
  | 'form-reset'
export type SelectOpenChangeDetails = ChangeDetails<SelectOpenChangeReason>
export type SelectValueChangeDetails = ChangeDetails<SelectValueChangeReason>
export type SelectActions = { close: () => void }
// labels for the value before, or instead of, the items' own text
export type SelectItems =
  | Readonly<Record<string, ReactNode>>
  | readonly { value: string; label: ReactNode }[]
export type SelectValue<Multiple extends boolean> = Multiple extends true
  ? string[]
  : string | null

export type SelectRootProps<Multiple extends boolean> = {
  value?: SelectValue<Multiple>
  defaultValue?: SelectValue<Multiple>
  onValueChange?: (
    value: SelectValue<Multiple>,
    details: SelectValueChangeDetails,
  ) => void
  multiple?: Multiple
  open?: boolean
  defaultOpen?: boolean
  onOpenChange?: (open: boolean, details: SelectOpenChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  actionsRef?: Ref<SelectActions>
  items?: SelectItems
  disabled?: boolean
  readOnly?: boolean
  required?: boolean
  name?: string
  form?: string
  // locks page scroll while open, unless a touch opened it
  modal?: boolean
  // web: 'sheet' presents the list in a bottom sheet, and 'adaptive' does below
  // 600px wide, as an adaptive Dialog does; iOS presents its own
  presentation?: PopupPresentation
  children: ReactNode
}

function isItemList(
  items: SelectItems,
): items is readonly { value: string; label: ReactNode }[] {
  return Array.isArray(items)
}

export function listSelectItems(
  items: SelectItems,
): readonly { value: string; label: ReactNode }[] {
  return isItemList(items)
    ? items
    : Object.entries(items).map(([value, label]) => ({ value, label }))
}

export function lookupItem(items: SelectItems | undefined, value: string): ReactNode {
  if (!items) return undefined
  if (isItemList(items)) return items.find((item) => item.value === value)?.label
  return Object.hasOwn(items, value) ? items[value] : undefined
}

export function toValueList(value: string | string[] | null | undefined) {
  if (value === undefined) return undefined
  if (value === null) return []
  return Array.isArray(value) ? value : [value]
}

export type SelectLabelState = { disabled: boolean }
export type SelectTriggerState = {
  open: boolean
  disabled: boolean
  readOnly: boolean
  placeholder: boolean
}
export type SelectValueState = { placeholder: boolean }
export type SelectPopupState = {
  open: boolean
  side: PopupSide | 'none' | undefined
  align: PopupAlign | undefined
}
export type SelectScrollArrowState = { direction: 'up' | 'down' }
export type SelectItemState = {
  selected: boolean
  highlighted: boolean
  disabled: boolean
}

export type SelectValueProps = Omit<PartProps<SelectValueState>, 'children'> & {
  placeholder?: ReactNode
  children?: ReactNode | ((value: string | string[] | null) => ReactNode)
}
export type SelectPopupProps = PartProps<SelectPopupState> & {
  side?: PopupSide
  align?: PopupAlign
  sideOffset?: number
  alignOffset?: number
  collisionPadding?: number
  alignItemWithTrigger?: boolean
}
// `label` names the item where its text is not its title, for the value,
// typeahead and autofill
export type SelectItemProps = Omit<PartProps<SelectItemState>, 'value' | 'label'> & {
  value: string
  disabled?: boolean
  label?: string
}
