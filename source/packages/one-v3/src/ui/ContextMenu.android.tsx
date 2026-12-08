import { isValidElement } from 'react'
import { AndroidMenuTrigger } from './menuTrigger.android'
import { renderPart } from './parts'
import type { ContextMenuTriggerProps } from './menuTypes'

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
  MenuActions as ContextMenuActions,
  MenuOpenChangeDetails as ContextMenuOpenChangeDetails,
  MenuValueChangeDetails as ContextMenuValueChangeDetails,
} from './menuContext'
export type {
  CheckableItemState,
  ContextMenuTriggerState as TriggerState,
  ItemState,
  PopupState,
} from './menuTypes'

// as on iOS, the trigger adds no layout box when its child element can take the menu
export function Trigger({ children, ...props }: ContextMenuTriggerProps) {
  if (!props.render && isValidElement(children))
    return renderPart(
      'div',
      { open: false },
      {
        style: { display: 'contents' },
        children: (
          <AndroidMenuTrigger
            label={children}
            accessibilityLabel={props['aria-label']}
            contextMenu
          >
            {children}
          </AndroidMenuTrigger>
        ),
      },
      props,
    )
  return (
    <AndroidMenuTrigger
      label={children}
      accessibilityLabel={props['aria-label']}
      contextMenu
    >
      {renderPart('div', { open: false }, { children }, props)}
    </AndroidMenuTrigger>
  )
}
