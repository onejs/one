import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeOutlineGroup from '../specs/OneNativeOutlineGroupNativeComponent.native'
import NativeOutlineRow from '../specs/OneNativeOutlineRowNativeComponent.native'
import type { OutlineGroupProps } from '../listTypes'
import type { ReactNode } from 'react'

type OutlineNode = { id: string; children: OutlineNode[] | null }

// the tree as native's node shape plus each node's row content, in tree order.
function outlineRows<Item extends object>(
  data: readonly Item[],
  idKey: keyof Item | 'id',
  childrenKey: keyof Item,
  row: (item: Item) => ReactNode,
  seen: Set<string>,
  rows: { id: string; content: ReactNode }[],
): OutlineNode[] {
  return data.map((item) => {
    const raw: unknown = Reflect.get(item, idKey)
    if (typeof raw !== 'string' && typeof raw !== 'number')
      throw new Error(
        `iOS.OutlineGroup item ids must be strings or numbers; ${String(idKey)} is ${typeof raw}`,
      )
    const id = String(raw)
    if (seen.has(id))
      throw new Error(`iOS.OutlineGroup item id ${id} appears twice in the tree`)
    seen.add(id)
    const content = row(item)
    assertOneNativeChildren(content, 'iOS.OutlineGroup')
    rows.push({ id, content })
    const next = item[childrenKey]
    if (next === undefined || next === null) return { id, children: null }
    if (!Array.isArray(next))
      throw new Error(
        `iOS.OutlineGroup ${String(childrenKey)} must be an array of items or null`,
      )
    return { id, children: outlineRows(next, idKey, childrenKey, row, seen, rows) }
  })
}

// SwiftUI builds each row from its node, so native owns the disclosure state and the
// row content stays React's: every node's closure result mounts as a row native finds
// by id. place it in a Swift.List, Form or Section, where SwiftUI draws the disclosure rows.
export function OutlineGroup<Item extends object>({
  data,
  idKey,
  childrenKey,
  children,
  style,
  swiftStyle,
  ...props
}: OutlineGroupProps<Item>) {
  if (typeof children !== 'function')
    throw new Error(
      'iOS.OutlineGroup takes a render function of its item; pass (item) => content',
    )
  if (!Array.isArray(data))
    throw new Error('iOS.OutlineGroup data must be an array of items')
  if (childrenKey === undefined)
    throw new Error(
      "iOS.OutlineGroup needs childrenKey, the property holding each item's child items",
    )
  const rows: { id: string; content: ReactNode }[] = []
  const tree = outlineRows(data, idKey ?? 'id', childrenKey, children, new Set(), rows)
  return (
    <NativeOutlineGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      tree={JSON.stringify(tree)}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      {rows.map((row) => (
        <NativeOutlineRow key={row.id} rowId={row.id}>
          <InsideContainer value={true}>{row.content}</InsideContainer>
        </NativeOutlineRow>
      ))}
    </NativeOutlineGroup>
  )
}

// SwiftUI's Canvas: React records the renderer's GraphicsContext calls and native replays
// them. the renderer runs once native reports the canvas size, so the first frame is blank.
