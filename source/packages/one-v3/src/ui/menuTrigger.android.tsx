import { showAndroidMenu } from '@one/runtime/android/menu'
import { menuTriggerRecord } from '@one/runtime/android/menu-trigger'
import { AndroidContextMenuTrigger } from '@one/runtime/android/menu-trigger'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { useLayoutEffect, useRef, type ReactNode } from 'react'
import { useNativeMenu } from './menuNative'
import type { ContextMenuItem } from '@one/runtime/ios/native-context-menu'
import type { PeachInstance } from '@one/runtime/web/react-client'

type AndroidMenuItem = {
  id: string
  type: 'action' | 'submenu' | 'controlGroup'
  title: string
  parentId?: string
  state?: ContextMenuItem['state']
  disabled?: boolean
  destructive?: boolean
}

function appendItems(
  into: AndroidMenuItem[],
  items: readonly ContextMenuItem[],
  parentId?: string,
) {
  for (const item of items) {
    const id = item.id ?? `group-${into.length}`
    into.push({
      id,
      title: item.title,
      parentId,
      state: item.state,
      disabled: item.attributes?.includes('disabled'),
      destructive: item.attributes?.includes('destructive'),
      type: item.children ? (item.inline ? 'controlGroup' : 'submenu') : 'action',
    })
    if (item.children) appendItems(into, item.children, id)
  }
}

export function AndroidMenuTrigger({
  children,
  label,
  accessibilityLabel,
  disabled = false,
  contextMenu = false,
}: {
  children: ReactNode
  label: ReactNode
  accessibilityLabel?: string
  disabled?: boolean
  contextMenu?: boolean
}) {
  const { menu, onEvent, accessibilityLabel: inferredLabel } = useNativeMenu(label)
  const anchor = useRef<PeachInstance>(null)
  const controller = useRef<{ send(spec: object): void }>(null)
  const active = useRef(false)
  const latest = useRef(onEvent)
  useLayoutEffect(() => {
    latest.current = onEvent
    controller.current?.send(menuTriggerRecord(disabled ? 0 : 2))
  })
  const open = (node: number) => {
    if (disabled || active.current) return
    const items: AndroidMenuItem[] = []
    appendItems(items, menu.children)
    if (!items.length) return
    const result = showAndroidMenu(node, items)
    active.current = true
    onEvent({ event: 'willShow', payload: {} })
    onEvent({ event: 'didShow', payload: {} })
    void result.then((selected) => {
      active.current = false
      const notify = latest.current
      if (selected) notify({ event: 'action', payload: { id: selected.id } })
      notify({ event: 'willHide', payload: {} })
      notify({ event: 'didHide', payload: {} })
    })
  }
  if (contextMenu) {
    return (
      <AndroidContextMenuTrigger disabled={disabled} onOpen={open}>
        {children}
      </AndroidContextMenuTrigger>
    )
  }
  return (
    <NativeContainer
      ref={anchor}
      kind="menuTrigger"
      controller={controller}
      accessible
      accessibilityRole="button"
      accessibilityLabel={accessibilityLabel ?? inferredLabel}
      accessibilityState={{ disabled }}
      onEvent={({ event }) => {
        if (event === 'open' && anchor.current) open(anchor.current.node)
      }}
    >
      {children}
    </NativeContainer>
  )
}
