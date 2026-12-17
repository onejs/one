import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { useMemo, type ReactNode } from 'react'
import { useControlled } from './controlled'
import { assertSwiftUIValue } from './generated/swiftui'
import { MenuHost, MenuSlot, menuSystemVersion } from './menuHost'
import { flattenMenuItems } from './menuItems'
import type { ViewStyle } from '../style/nativeStyleTypes'
import type { ContextMenuProps, MenuProps } from './types'

export function Menu(props: MenuProps) {
  return <MenuPresentation {...props} presentation="menu" />
}

// the same menu content on SwiftUI's other presentation: long press instead of tap, and the
// trigger keeps its own touches rather than handing them to the menu.
export function ContextMenu(props: ContextMenuProps) {
  return (
    <MenuPresentation
      {...props}
      accessibilityLabel={props.accessibilityLabel ?? ''}
      presentation="contextMenu"
    />
  )
}

function MenuPresentation({
  items,
  onAction,
  primaryAction,
  children,
  onValueChange,
  onPickerChange,
  revision = 0,
  menuOrder = 'automatic',
  menuActionDismissBehavior = 'automatic',
  disabled = false,
  accessibilityLabel,
  presentation,
  preview,
  ...props
}: MenuProps & { presentation: string; preview?: ReactNode }) {
  // growing an intrinsic trigger stretches an auto-height host to Yoga's entire proposal
  const { height, flex, flexGrow } = flattenStyleObject<ViewStyle>(props.style) ?? {}
  const fills =
    (height != null && height !== 'auto') || Number(flex) > 0 || Number(flexGrow) > 0
  const iosVersion = menuSystemVersion()
  const component = presentation === 'contextMenu' ? 'iOS.ContextMenu' : 'iOS.Menu'
  assertSwiftUIValue(`${component}.menuOrder`, 'MenuOrder', menuOrder, iosVersion)
  assertSwiftUIValue(
    `${component}.menuActionDismissBehavior`,
    'MenuActionDismissBehavior',
    menuActionDismissBehavior,
    iosVersion,
  )
  const nativeItems = useMemo(
    () => flattenMenuItems(items, iosVersion, component),
    [items, iosVersion, component],
  )
  if (!onValueChange && nativeItems.some((item) => item.type === 'toggle')) {
    const name = presentation === 'contextMenu' ? 'ContextMenu' : 'Menu'
    throw new Error(`Swift.${name} with toggles requires onValueChange`)
  }
  if (!onPickerChange && nativeItems.some((item) => item.type === 'picker')) {
    throw new Error('iOS.Menu with a Picker requires onPickerChange')
  }
  const controlled = useControlled<{
    id: string
    value: boolean
    sourceIndex: number
    eventCount: number
    revision: number
  }>((event) => onValueChange?.(event.id, event.value, event.sourceIndex), revision)
  const pickerControlled = useControlled<{
    id: string
    value: string
    eventCount: number
    revision: number
  }>((event) => onPickerChange?.(event.id, event.value), revision)
  return (
    <MenuHost
      {...props}
      items={nativeItems}
      revision={revision}
      acknowledgedEvent={controlled.acknowledgedEvent}
      pickerAcknowledgedEvent={pickerControlled.acknowledgedEvent}
      menuOrder={menuOrder}
      menuActionDismissBehavior={menuActionDismissBehavior}
      triggerLabel={accessibilityLabel}
      disabled={disabled}
      hasPrimaryAction={presentation === 'menu' && !!primaryAction}
      presentation={presentation}
      onNativeMenuAction={({ nativeEvent }) => onAction(nativeEvent.id)}
      onNativeMenuPrimaryAction={() => primaryAction?.()}
      onNativeMenuValueChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
      onNativeMenuPickerChange={({ nativeEvent }) =>
        pickerControlled.onNativeChange(nativeEvent)
      }
    >
      <MenuSlot
        collapsable={false}
        style={fills ? { flexGrow: 1, flexShrink: 1 } : undefined}
      >
        {children}
      </MenuSlot>
      {preview != null && (
        <MenuSlot
          collapsable={false}
          pointerEvents="none"
          style={{ position: 'absolute' }}
        >
          {preview}
        </MenuSlot>
      )}
    </MenuHost>
  )
}
