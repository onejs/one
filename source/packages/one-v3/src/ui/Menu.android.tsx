import { AndroidMenuTrigger } from './menuTrigger.android'
import { controlAttributes, renderPart } from './parts'
import type { MenuTriggerProps } from './menuTypes'

export {
  Root,
  Popup,
  Arrow,
  Item,
  CheckboxItem,
  RadioGroup,
  RadioItem,
  Group,
  GroupLabel,
  Separator,
  RadioItemIndicator,
  CheckboxItemIndicator,
  ItemIcon,
  ItemSubtitle,
  SubmenuRoot,
  SubmenuTrigger,
} from './menuNative'
export type {
  MenuActions,
  MenuAlign,
  MenuOpenChangeDetails,
  MenuOpenChangeReason,
  MenuSide,
  MenuValueChangeDetails,
} from './menuContext'
export type {
  CheckableItemState,
  ItemState,
  MenuCheckboxItemProps,
  MenuArrowProps,
  MenuGroupProps,
  MenuItemIconProps,
  MenuItemSubtitleProps,
  MenuItemIndicatorProps,
  MenuItemProps,
  MenuPopupProps,
  MenuRadioGroupProps,
  MenuRadioItemProps,
  MenuRootProps,
  MenuSubmenuRootProps,
  MenuSubmenuTriggerProps,
  MenuTriggerProps,
  PopupState,
  SubmenuTriggerState,
  TriggerState,
} from './menuTypes'

export function Trigger({ children, disabled = false, ...props }: MenuTriggerProps) {
  return (
    <AndroidMenuTrigger
      label={children}
      accessibilityLabel={props['aria-label']}
      disabled={disabled}
    >
      {renderPart(
        'div',
        { open: false, disabled },
        { ...controlAttributes, children },
        props,
      )}
    </AndroidMenuTrigger>
  )
}
