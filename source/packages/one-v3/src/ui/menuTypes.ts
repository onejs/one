import type { SFSymbolName } from '../platform/types'
import type {
  MenuActions,
  MenuAlign,
  MenuOpenChangeDetails,
  MenuSide,
  MenuValueChangeDetails,
} from './menuContext'
import type { PartProps } from './parts'
import type { PopupPresentation } from './primitives/popover'
import type { Orientation } from './primitives/roving'
import type { ReactNode, Ref } from 'react'

// the parts' props on every platform; a platform ignores what its menu has no use for

export type TriggerState = { open: boolean; disabled: boolean }
export type PopupState = {
  open: boolean
  side: MenuSide | undefined
  align: MenuAlign | undefined
}
export type ItemState = { highlighted: boolean; disabled: boolean; destructive: boolean }
export type CheckableItemState = Omit<ItemState, 'destructive'> & { checked: boolean }

export type MenuRootProps = {
  // web: 'sheet' presents the menu in a bottom sheet, where a submenu opens as a
  // page with a row back, and 'adaptive' does below 600px wide, as an adaptive
  // Dialog does. native menus present their own
  presentation?: PopupPresentation
  // web: the open state the app owns, and the state an uncontrolled menu mounts
  // with. a press or dismiss the app does not take never shows or hides the menu
  open?: boolean
  defaultOpen?: boolean
  onOpenChange?: (open: boolean, details: MenuOpenChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  actionsRef?: Ref<MenuActions>
  children: ReactNode
}
export type MenuTriggerProps = PartProps<TriggerState>
export type MenubarState = { orientation: Orientation; hasSubmenuOpen: boolean }
export type MenubarProps = PartProps<MenubarState> & {
  orientation?: Orientation
  loopFocus?: boolean
  disabled?: boolean
}
export type MenuPopupProps = PartProps<PopupState> & {
  side?: MenuSide
  align?: MenuAlign
  sideOffset?: number
  alignOffset?: number
  collisionPadding?: number
}
// points from the popup at what it opened from; native menus draw none
export type MenuArrowProps = PartProps<PopupState>
export type MenuGroupProps = PartProps<object>
export type MenuRadioGroupProps = PartProps<object> & {
  value: string | undefined
  onValueChange: (value: string, details: MenuValueChangeDetails) => void
}

// `label` names the item where its children are not plain text: the
// typeahead reads it on web, and it is the row's title in the iOS menu
type ItemOwnProps = { disabled?: boolean; closeOnClick?: boolean; label?: string }
export type MenuItemProps = PartProps<ItemState> &
  ItemOwnProps & { destructive?: boolean; command?: string }
export type MenuCheckboxItemProps = PartProps<CheckableItemState> &
  ItemOwnProps & {
    checked: boolean
    onCheckedChange: (checked: boolean, details: MenuValueChangeDetails) => void
  }
export type MenuRadioItemProps = PartProps<CheckableItemState> &
  ItemOwnProps & { value: string }
export type MenuItemIndicatorProps = PartProps<CheckableItemState>
// the item's icon: on iOS the SF Symbol `ios.name`, on web its children
export type MenuItemIconProps = PartProps<object> & { ios?: { name: SFSymbolName } }
// the item's second line
export type MenuItemSubtitleProps = PartProps<object>

export type SubmenuTriggerState = {
  open: boolean
  highlighted: boolean
  disabled: boolean
}
export type MenuSubmenuRootProps = Omit<
  MenuRootProps,
  'actionsRef' | 'presentation' | 'open' | 'defaultOpen'
>
export type MenuSubmenuTriggerProps = PartProps<SubmenuTriggerState> &
  Omit<ItemOwnProps, 'closeOnClick'>

export type ContextMenuTriggerState = { open: boolean }
export type ContextMenuTriggerProps = PartProps<ContextMenuTriggerState>
