import { NativeTapMenu } from '@one/runtime/ios/native-context-menu'
import { isValidElement, useMemo } from 'react'
import { useNativeMenu } from './menuNative'
import { controlAttributes, renderPart } from './parts'
import type { MenuTriggerProps } from './menuTypes'
import type { ElementProps } from './parts'

// the system's menu, opened by a tap or click on the trigger; menuNative reads the parts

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

const ENABLED_TRIGGER_STATE = { open: false, disabled: false } as const
const DISABLED_TRIGGER_STATE = { open: false, disabled: true } as const

export function Trigger({
  children,
  disabled = false,
  'data-testid': identifier,
  'aria-label': explicitLabel,
  ...props
}: MenuTriggerProps) {
  const trigger = renderPart(
    'div',
    disabled ? DISABLED_TRIGGER_STATE : ENABLED_TRIGGER_STATE,
    {
      ...controlAttributes,
      ...(disabled ? { 'data-disabled': '' } : undefined),
      ...(explicitLabel !== undefined ? { 'aria-label': explicitLabel } : undefined),
      children,
    },
    props,
  )
  const triggerProps = isValidElement<ElementProps>(trigger) ? trigger.props : undefined
  const label = triggerProps?.['aria-label'] ?? explicitLabel
  const testId = triggerProps?.['data-testid'] ?? identifier
  const {
    menu,
    accessibilityLabel: inferredLabel,
    onEvent,
  } = useNativeMenu(
    label !== undefined ? undefined : (triggerProps?.children ?? children),
  )
  const accessibilityLabel = label ?? inferredLabel
  const accessibilityIdentifier = typeof testId === 'string' ? testId : undefined
  const accessibility = useMemo(
    () => ({
      label: accessibilityLabel,
      identifier: accessibilityIdentifier,
    }),
    [accessibilityIdentifier, accessibilityLabel],
  )
  return (
    <NativeTapMenu
      disabled={disabled}
      menu={menu}
      accessibility={accessibility}
      onEvent={onEvent}
    >
      {trigger}
    </NativeTapMenu>
  )
}
