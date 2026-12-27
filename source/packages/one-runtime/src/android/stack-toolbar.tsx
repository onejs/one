import { useLayoutEffect, useRef, type ComponentProps } from 'react'
import { useWindowSize } from '../../../one-v3/src/platform/windowSize'
import {
  dispatchHeaderSearch,
  type MenuEntry,
} from '../../../one-v3/src/router/uikitStackTypes'
import { ContainerKind, ContainerRecord } from '../ios/container-record'
import { NativeContainer } from '../ios/native-container'
import { showAndroidMenu } from './menu'
import type { UIKitStack } from '../ios/uikit-stack'
import type { PeachInstance } from '../web/react-client'

export const androidToolbarHeight = 56

async function showToolbarMenu(node: number, entries: MenuEntry[]) {
  const rows: object[] = []
  const actions = new Map<string, () => void>()
  function append(items: MenuEntry[], parentId?: string) {
    for (const item of items) {
      const id = String(rows.length)
      const type = item.type === 'submenu' && item.inline ? 'controlGroup' : item.type
      rows.push({ ...item, type, title: item.label, parentId, id })
      if (item.type === 'submenu') append(item.items, id)
      else actions.set(id, item.onClick)
    }
  }
  append(entries)
  const selection = await showAndroidMenu(node, rows, 0x800005) // Gravity.END
  if (selection) actions.get(selection.id)?.()
}

export function AndroidStackToolbar({
  options,
  name,
  onBack,
}: {
  options: ComponentProps<typeof UIKitStack>['descriptors'][string]['options']
  name: string
  onBack?: () => void
}) {
  useWindowSize()
  const anchor = useRef<PeachInstance>(null)
  const controller = useRef<{ send(spec: object): void }>(null)
  const title =
    (typeof options.headerTitle === 'string' ? options.headerTitle : options.title) ??
    name
  const { safeArea } = __peachCall('deviceMetrics')
  const style = options.headerStyle
  const background =
    style && typeof style === 'object' && 'backgroundColor' in style
      ? style.backgroundColor
      : undefined
  const search = options.headerSearchBarOptions
  const placeholder = search?.placeholder
  const backLabel = options.headerBackTitle ?? 'Back'
  const context = { canGoBack: !!onBack, tintColor: 'currentColor' }
  const actions = [
    ...(options.unstable_headerLeftItems?.(context) ?? []),
    ...(options.unstable_headerRightItems?.(context) ?? []),
  ]
    .filter((item) => item.type === 'menu' || item.type === 'button')
    .filter((item) => item.type === 'menu' || item.label)
  const back = !!onBack && options.headerBackVisible !== false
  useLayoutEffect(() => {
    const record = new ContainerRecord(ContainerKind.androidToolbar)
      .string(title)
      .number(safeArea.top)
      .flag(back)
      .string(backLabel)
      .string(search ? (placeholder ?? 'Search') : undefined)
      .count(actions.length)
    for (const action of actions)
      record
        .string(action.label || '⋮')
        .flag(action.disabled)
        .string(action['aria-label'])
    controller.current?.send(record)
  })
  // a clear bar with nothing in it would only take the page's touches
  if (options.headerTransparent && !title && !back && !search && !actions.length)
    return null
  return (
    <NativeContainer
      ref={anchor}
      kind="androidToolbar"
      controller={controller}
      style={{
        height: androidToolbarHeight + safeArea.top,
        flexShrink: 0,
        ...(options.headerTransparent
          ? { position: 'absolute', top: 0, left: 0, width: '100%', zIndex: 1 }
          : null),
        backgroundColor: typeof background === 'string' ? background : undefined,
      }}
      onEvent={({ event, payload }) => {
        if (event === 'back') {
          onBack?.()
          return
        }
        if (event === 'action') {
          if (typeof payload.index !== 'number') return
          const action = actions[payload.index]
          if (action?.type === 'button') action.onClick()
          else if (action?.type === 'menu' && anchor.current)
            void showToolbarMenu(anchor.current.node, action.menu.items)
          return
        }
        dispatchHeaderSearch(search, event, payload.text)
      }}
    />
  )
}
