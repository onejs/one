import { showAndroidMenu } from '@one/runtime/android/menu'
import { menuTriggerRecord } from '@one/runtime/android/menu-trigger'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import { NativeContainer } from '../react-native/native-container'
import type { CoreViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Action = {
  id?: string
  title: string
  titleColor?: number
  image?: string
  imageColor?: number
  state?: string
  attributes?: { destructive?: boolean; disabled?: boolean; hidden?: boolean }
  subactions?: readonly Action[]
}

type Props = CoreViewProps & {
  actions: readonly Action[]
  actionsHash?: string
  isAnchoredToRight?: boolean
  shouldOpenOnLongPress?: boolean
  title?: string
  themeVariant?: string
  onOpenMenu?: (event: { nativeEvent: object }) => void
  onCloseMenu?: (event: { nativeEvent: object }) => void
  onPressAction?: (event: { nativeEvent: { event: string } }) => void
}

export const NativeMenuView = forwardRef<PeachInstance, Props>(function NativeMenuView(
  {
    actions,
    actionsHash: _actionsHash,
    isAnchoredToRight,
    shouldOpenOnLongPress,
    title: _title,
    themeVariant: _themeVariant,
    onOpenMenu,
    onCloseMenu,
    onPressAction,
    ...props
  },
  ref,
) {
  const instance = useRef<PeachInstance>(null)
  const controller = useRef<{ send(spec: object): void }>(null)
  const open = () => {
    if (!instance.current) return
    const items = actions.flatMap((action, index) => {
      const item = { ...action, ...action.attributes }
      if (!action.subactions?.length)
        return [{ ...item, id: action.id ?? '', type: 'action' }]
      const group = `submenu-${index}`
      return [
        { ...item, id: group, type: 'submenu' },
        ...action.subactions.map((child) => ({
          ...child,
          ...child.attributes,
          id: child.id ?? '',
          parentId: group,
          type: 'action',
        })),
      ]
    })
    const result = showAndroidMenu(
      instance.current.node,
      items,
      isAnchoredToRight ? 5 : 3,
    )
    onOpenMenu?.({ nativeEvent: {} })
    void result.then((selection) => {
      if (selection) onPressAction?.({ nativeEvent: { event: selection.id } })
      onCloseMenu?.({ nativeEvent: {} })
    })
  }
  const latest = useRef(open)
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    latest.current = open
    controller.current?.send(menuTriggerRecord(shouldOpenOnLongPress ? 3 : 2))
  })
  useLayoutEffect(
    () => registerCommands(instance.current!.node, { show: () => latest.current() }),
    [],
  )
  return (
    <NativeContainer
      {...props}
      ref={instance}
      kind="menuTrigger"
      controller={controller}
      onEvent={({ event }) => {
        if (event === 'open') latest.current()
      }}
    />
  )
})
