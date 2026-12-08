import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import { nativeRef } from '../native/ref'
import { ContainerKind, ContainerRecord } from './container-record'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from './native-container'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'

// react native codegen requires its own inline copy of the item contract.
export type NativeMenuItem = Readonly<{
  parentId: string
  type: string
  id: string
  title: string
  systemImage: string
  role: string
  disabled: boolean
  hidden: boolean
  help: string
  controlGroupStyle: string
  values: ReadonlyArray<boolean>
  selection: string
  menuOrder: string
  menuActionDismissBehavior: string
}>
type NativeEvent<T> = (event: { nativeEvent: T }) => void
type Props = ViewProps & {
  items: readonly NativeMenuItem[]
  triggerLabel: string
  disabled: boolean
  hasPrimaryAction: boolean
  menuOrder: string
  menuActionDismissBehavior: string
  presentation: string
  acknowledgedEvent: number
  revision: number
  pickerAcknowledgedEvent: number
  onNativeMenuAction?: NativeEvent<{ id: string }>
  onNativeMenuPrimaryAction?: NativeEvent<{ kind: string }>
  onNativeMenuValueChange?: NativeEvent<{
    id: string
    value: boolean
    sourceIndex: number
    eventCount: number
    revision: number
  }>
  onNativeMenuPickerChange?: NativeEvent<{
    id: string
    value: string
    eventCount: number
    revision: number
  }>
}

// native/core/containers/native_menu_record.h reads these in this order
function nativeMenuRecord(props: Props) {
  const out = new ContainerRecord(ContainerKind.nativeMenu)
    .string(props.triggerLabel)
    .flag(props.disabled)
    .flag(props.hasPrimaryAction)
    .string(props.menuOrder)
    .string(props.menuActionDismissBehavior)
    .string(props.presentation)
    .number(props.acknowledgedEvent)
    .number(props.pickerAcknowledgedEvent)
    .number(props.revision)
    .string(props.testID)
    .count(props.items.length)
  for (const item of props.items) {
    out
      .string(item.parentId)
      .string(item.type)
      .string(item.id)
      .string(item.title)
      .string(item.systemImage)
      .string(item.role)
      .flag(item.disabled)
      .flag(item.hidden)
      .string(item.help)
      .string(item.controlGroupStyle)
      .count(item.values.length)
    for (const value of item.values) out.flag(value)
    out
      .string(item.selection)
      .string(item.menuOrder)
      .string(item.menuActionDismissBehavior)
  }
  return out
}

export const NativeMenu = forwardRef<PeachInstance, Props>(
  function NativeMenu(props, ref) {
    const controller = useRef<{ send(record: ContainerRecord): void }>(null)
    const instance = useRef<PeachInstance>(null)
    const {
      children,
      style,
      onNativeMenuAction,
      onNativeMenuPrimaryAction,
      onNativeMenuValueChange,
      onNativeMenuPickerChange,
    } = props
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      controller.current!.send(nativeMenuRecord(props))
    })
    const onEvent = ({ event, payload }: ContainerEvent) => {
      const { id, kind, value, sourceIndex, eventCount, revision } = payload
      if (event === 'primaryAction' && typeof kind === 'string') {
        onNativeMenuPrimaryAction?.({ nativeEvent: { kind } })
      } else if (event === 'action' && typeof id === 'string') {
        onNativeMenuAction?.({ nativeEvent: { id } })
      } else if (
        typeof id === 'string' &&
        typeof eventCount === 'number' &&
        typeof revision === 'number'
      ) {
        if (event === 'pickerChange' && typeof value === 'string')
          onNativeMenuPickerChange?.({ nativeEvent: { id, value, eventCount, revision } })
        if (
          event === 'valueChange' &&
          typeof value === 'boolean' &&
          typeof sourceIndex === 'number'
        )
          onNativeMenuValueChange?.({
            nativeEvent: { id, value, sourceIndex, eventCount, revision },
          })
      }
    }
    return (
      <NativeContainer
        ref={instance}
        controller={controller}
        kind="menu"
        style={style}
        onEvent={onEvent}
      >
        {children}
      </NativeContainer>
    )
  },
)
