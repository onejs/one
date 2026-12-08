import type { ContainerRecord, MenuElement } from '../ios/container-record'

type ToolbarChoice = {
  id: string
  label?: string
  image?: string
  disabled?: boolean
  badge?: string | number
  // a view node the toolbar draws as the choice's template image, in place of image
  iconNode?: number
}

export type MacToolbarItem =
  | { kind: 'space' | 'flexibleSpace' }
  | { kind: 'group'; id: string; selectedIndex: number; items: ToolbarChoice[] }
  | (ToolbarChoice & {
      kind: 'action' | 'menu'
      hint?: string
      accessibilityLabel?: string
      menu?: MenuElement[]
    })

export function writeMacToolbarChoice(record: ContainerRecord, item: ToolbarChoice) {
  record.string(item.id).string(item.label).string(item.image).flag(item.disabled)
  record.optionalNumber(typeof item.badge === 'number' ? item.badge : undefined)
  record.string(typeof item.badge === 'string' ? item.badge : undefined)
  record.optionalNumber(item.iconNode)
}

export function writeMacToolbarItems(
  record: ContainerRecord,
  items: readonly MacToolbarItem[] | undefined,
) {
  record.count(items?.length ?? 0)
  for (const item of items ?? []) {
    record.choice(['space', 'flexibleSpace', 'group', 'action', 'menu'], item.kind)
    if ('id' in item) {
      if (item.kind === 'group') {
        record.string(item.id).number(item.selectedIndex).count(item.items.length)
        for (const choice of item.items) writeMacToolbarChoice(record, choice)
      } else {
        writeMacToolbarChoice(record, item)
        record.string(item.hint).string(item.accessibilityLabel)
        if (item.kind === 'menu') {
          record.count(item.menu?.length ?? 0)
          for (const entry of item.menu ?? []) record.menu(entry)
        }
      }
    }
  }
}
