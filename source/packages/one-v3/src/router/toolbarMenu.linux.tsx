import { onLinuxDesktopEvent } from '@one/runtime/linux/desktop-events'
import { PeachInstance } from '@one/runtime/web/react-client'
import { useLayoutEffect, useRef } from 'react'
import type { HeaderItem, MenuEntry } from './uikitStackTypes'

type LinuxMenuItem = {
  label: string
  disabled?: boolean
  inline?: boolean
  checked?: boolean
  items?: LinuxMenuItem[]
}

declare global {
  function __peachCall(
    op: 'linuxMenu',
    node: number,
    menu: {
      label: string
      description: string
      disabled?: boolean
      items: LinuxMenuItem[]
    },
  ): void
}

// gtk answers with the number of the chosen action, counted in order
function menuItems(entries: MenuEntry[], actions: (() => void)[]): LinuxMenuItem[] {
  return entries.flatMap((entry): LinuxMenuItem[] => {
    if (entry.type === 'submenu')
      return [
        {
          label: entry.label,
          inline: entry.inline,
          items: menuItems(entry.items, actions),
        },
      ]
    if (entry.hidden) return []
    actions.push(entry.onClick)
    return [
      {
        label: entry.label,
        disabled: entry.disabled,
        checked: entry.state === undefined ? undefined : entry.state === 'on',
      },
    ]
  })
}

export function ToolbarMenu({ item }: { item: Extract<HeaderItem, { type: 'menu' }> }) {
  const box = useRef<PeachInstance>(null)
  const latest = useRef<(() => void)[]>([])
  // no SF Symbols here, so a menu with an icon and no text gets gtk's "more" icon
  const label = item.label || (item.icon ? '' : item.menu.title) || ''
  const actions: (() => void)[] = []
  const menu = JSON.stringify({
    label,
    description: item['aria-label'] ?? item.menu.title ?? label,
    disabled: item.disabled,
    items: menuItems(item.menu.items, actions),
  })
  useLayoutEffect(() => {
    latest.current = actions
  })
  // a new model closes an open menu, so it is sent only when it differs
  useLayoutEffect(() => {
    __peachCall('linuxMenu', box.current!.node, JSON.parse(menu))
  }, [menu])
  useLayoutEffect(
    () =>
      onLinuxDesktopEvent(box.current!.node, 'linuxMenuSelected', (index) =>
        latest.current[index]?.(),
      ),
    [],
  )
  // the label and gtk's 16px arrow, or its icon, size the box the gtk button fills
  return (
    <div
      ref={(node: unknown) => {
        box.current = node instanceof PeachInstance ? node : null
      }}
      data-testid={item.identifier}
      style={{
        paddingBlock: 4,
        paddingInline: label ? '12px 28px' : 20,
        overflow: 'hidden',
        whiteSpace: 'nowrap',
        color: typeof item.tintColor === 'string' ? item.tintColor : undefined,
      }}
    >
      <span aria-hidden style={{ visibility: 'hidden' }}>
        {label || '\u200b'}
      </span>
    </div>
  )
}
