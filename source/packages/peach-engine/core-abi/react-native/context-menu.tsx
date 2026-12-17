import {
  NativeContextMenu,
  NativeTapMenu,
  type ContextMenuItem,
} from '@one/runtime/ios/native-context-menu'
import { nativeAccessibility } from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeView } from '@one/runtime/react-native/native-view'
import {
  type ForwardedRef,
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
} from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type {
  MenuActionConfig,
  MenuConfig,
  MenuElementConfig,
} from 'react-native-ios-context-menu/src/types/MenuConfig'

type Props = ViewProps & {
  menuConfig?: MenuConfig
  isContextMenuEnabled?: boolean
  shouldPreventLongPressGestureFromPropagating?: boolean
  onDidSetViewID?(event: MenuEvent): void
  isMenuPrimaryAction?: boolean
  onPressMenuItem?(event: MenuEvent): void
  onMenuWillShow?(event: MenuEvent): void
  onMenuDidShow?(event: MenuEvent): void
  onMenuWillHide?(event: MenuEvent): void
  onMenuDidHide?(event: MenuEvent): void
  onMenuWillCancel?(event: MenuEvent): void
  onMenuDidCancel?(event: MenuEvent): void
  onMenuWillCreate?(event: MenuEvent): void
}
type MenuEvent = { nativeEvent: object; stopPropagation(): void; persist(): void }
const event = (payload: object): MenuEvent => ({
  nativeEvent: payload,
  stopPropagation() {},
  persist() {},
})

function symbol(icon: MenuConfig['icon']): string | undefined {
  if (icon == null) return
  if ('type' in icon) {
    if (icon.type === 'IMAGE_EMPTY') return
    if (icon.type === 'IMAGE_SYSTEM') return icon.imageValue.systemName
  } else {
    if (icon.iconType === 'NONE') return
    if (icon.iconType === 'SYSTEM') return icon.iconValue
  }
  throw new Error('core context menus require system-image icons')
}
function menuItem(
  item: MenuElementConfig,
  actions: Map<string, MenuActionConfig>,
): ContextMenuItem {
  if ('actionKey' in item) {
    actions.set(item.actionKey, item)
    return {
      id: item.actionKey,
      title: item.actionTitle,
      subtitle: item.actionSubtitle,
      systemImage: symbol(item.icon),
      attributes: item.menuAttributes,
      state: item.menuState,
    }
  }
  if ('menuTitle' in item)
    return {
      title: item.menuTitle,
      subtitle: item.menuSubtitle,
      systemImage: symbol(item.icon),
      inline: item.menuOptions?.includes('displayInline'),
      children: item.menuItems?.map((child) => menuItem(child, actions)) ?? [],
    }
  throw new Error('core context menus require resolved menu elements')
}
function NativeMenu(
  {
    menuConfig,
    children,
    style,
    isContextMenuEnabled = true,
    onPressMenuItem,
    onMenuWillShow,
    onMenuDidShow,
    onMenuWillHide,
    onMenuDidHide,
    onMenuWillCancel,
    onMenuDidCancel,
    onMenuWillCreate,
    onDidSetViewID,
    isMenuPrimaryAction,
    ...viewProps
  }: Props,
  ref: ForwardedRef<PeachInstance>,
) {
  const instance = useRef<PeachInstance>(null)
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    const node = instance.current!.node
    onDidSetViewID?.(event({ viewID: String(node), reactTag: Number(node) }))
  }, [])
  const actions = new Map<string, MenuActionConfig>()
  const menu = menuItem(menuConfig ?? { menuTitle: '', menuItems: [] }, actions)
  const handlers = {
    willShow: onMenuWillShow,
    didShow: onMenuDidShow,
    willHide: onMenuWillHide,
    didHide: onMenuDidHide,
    willCancel: onMenuWillCancel,
    didCancel: onMenuDidCancel,
    willCreate: onMenuWillCreate,
  }
  const onEvent: Parameters<typeof NativeContextMenu>[0]['onEvent'] = ({
    event: name,
    payload,
  }) => {
    if (name === 'action') {
      const action = actions.get(String(payload.id))
      if (action) onPressMenuItem?.(event(action))
    } else if (name in handlers) Reflect.get(handlers, name)?.(event(payload))
  }
  if (!isMenuPrimaryAction) {
    return (
      <NativeContextMenu menu={menu} disabled={!isContextMenuEnabled} onEvent={onEvent}>
        <NativeView ref={instance} {...viewProps} style={style} collapsable={false}>
          {children}
        </NativeView>
      </NativeContextMenu>
    )
  }
  return (
    <NativeTapMenu
      ref={instance}
      menu={menu}
      style={style}
      disabled={!isContextMenuEnabled}
      accessibility={nativeAccessibility(viewProps)}
      onEvent={onEvent}
    >
      <NativeView {...viewProps} collapsable={false}>
        {children}
      </NativeView>
    </NativeTapMenu>
  )
}

export const NativeContextMenuView = forwardRef<PeachInstance, Props>(NativeMenu)
export const NativeContextMenuButton = forwardRef<PeachInstance, Props>(
  function NativeContextMenuButton(props, ref) {
    return (
      <NativeContextMenuView
        {...props}
        ref={ref}
        isMenuPrimaryAction={props.isMenuPrimaryAction ?? true}
      />
    )
  },
)
