import { NativeContextMenu } from '@one/runtime/ios/native-context-menu'
import { isValidElement } from 'react'
import { useNativeMenu } from './menuNative'
import { renderPart } from './parts'
import type { ContextMenuTriggerProps } from './menuTypes'

// the system's context menu, opened by a long press or right click on the trigger;
// menuNative reads the parts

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

const CLOSED_STATE = { open: false } as const

// the trigger adds no layout box: the interaction goes on its one child element,
// or on the render element; only text or several children need the trigger's own view
export function Trigger({ children, ...props }: ContextMenuTriggerProps) {
  const menu = useNativeMenu()
  if (!props.render && isValidElement(children))
    return renderPart(
      'div',
      CLOSED_STATE,
      {
        style: { display: 'contents' },
        children: (
          <NativeContextMenu menu={menu.menu} onEvent={menu.onEvent}>
            {children}
          </NativeContextMenu>
        ),
      },
      props,
    )
  return (
    <NativeContextMenu menu={menu.menu} onEvent={menu.onEvent}>
      {renderPart('div', CLOSED_STATE, { children }, props)}
    </NativeContextMenu>
  )
}
