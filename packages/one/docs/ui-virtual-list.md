---
title: "VirtualList"
description: "High-throughput virtualized lists with variable heights, followEnd chat anchoring, ahead-of-scroll prefetching, native scroll hosts, and swipe actions."
---

`one/ui` has four list and scrolling primitives: `VirtualList` for long lists of rows of any height, `Scroll` for a native scroll view, `List` and `ListItem` for rows, and `Swipeable` for actions revealed by a swipe.

<DocExample name="virtual-list" />

## `UI.VirtualList`

Use `UI.VirtualList` for a feed, chat, log or table that can grow past a few dozen items. It measures rows in the platform's scroll view and keeps the visible window plus overscan mounted.

Add `motion` to animate visible list changes. The default motion places prepended history immediately and preserves the visible row. A list also preserves its scroll anchor when you omit `motion`.

With `onSelectItem`, the list becomes the platform's selectable list: a UIKit table on iOS and a selection table on macOS (`listStyle`), with the system's selection and highlight.

```tsx fileName=components/ChatTimeline.tsx
import { type VirtualListHandle } from 'one'
import * as UI from 'one/ui'
import { useRef } from 'react'

type Message = {
  id: string
  body: string
  avatarUrl?: string
}

export function ChatTimeline({ messages }: { messages: readonly Message[] }) {
  const listRef = useRef<VirtualListHandle>(null)

  return (
    <UI.VirtualList
      ref={listRef}
      items={messages}
      itemKey={(item) => item.id}
      estimatedRowHeight={64}
      overscan={6}
      followEnd
      prefetchItem={(item) => ({
        markdown: item.body,
        images: item.avatarUrl ? [item.avatarUrl] : undefined,
      })}
      style={{ flex: 1 }}
      renderItem={(item) => (
        <article style={{ padding: 14 }}>
          <p style={{ margin: 0 }}>{item.body}</p>
        </article>
      )}
    />
  )
}
```

### Measure every loaded row

Set `measurement="exact"` and omit `estimatedRowHeight` to lay out the loaded rows at the list's actual width. The list mounts the visible rows first, then measures offscreen rows in small batches and keeps their heights by key. Native uses its layout and text engines. A web browser uses ordinary DOM layout. A jump to a distant index waits for the rows that determine its position and prepares the destination before scrolling. The list pauses offscreen work during a scroll while there is a measured viewport ahead and behind, and settles offscreen remeasurement after a live resize stops. Changing a row's data or index, the renderer, the width, or loaded fonts schedules fresh measurements. Keep the renderer stable when its output is unchanged. A row that needs data or an image size from the network can supply a placeholder and update when it arrives.

### `UI.VirtualList` props

| Prop | Type | Description |
| --- | --- | --- |
| `items` | `readonly T[]` | Ordered array of items to virtualize. |
| `itemKey` | `(item: T, index: number) => string \| number` | Stable unique key per item. Numeric keys skip string allocation on large lists. |
| `itemType` | `(item: T, index: number) => string \| number` | Opt-in row recycling by type. Reuses mounted row subtrees across items of the same type in stable slot order instead of unmounting and remounting. Disabled when `motion` is set. Keep per-item state outside the row or key stateful children by item ID. |
| `renderItem` | `(item: T, index: number) => ReactNode` | Renders one row. |
| `estimatedRowHeight` | `number` | Initial height used for an unmeasured row in the default mode. |
| `measurement` | `"exact"` | Measure all loaded rows and build scroll geometry from their measured sizes. |
| `overscan` | `number` | Rows kept mounted beyond each edge of the viewport (2 on the web). |
| `initialIndex` | `number` | Index shown first; with `followEnd` the list starts at its end. |
| `initialRowCount` | `number` | Rows rendered on the first pass (10). |
| `followEnd` | `boolean \| { threshold?: number \| string }` | Starts at the end and follows it as rows or the viewport change. A reader can return to the end within a threshold in pixels or as a percentage of the inset-adjusted viewport. The boolean uses the platform's default threshold. |
| `pinnedIndices` | `readonly number[]` | Rows kept mounted when outside the window. |
| `motion` | `true \| VirtualListMotion` | Uses default animations or overrides the policy for individual kinds of change. |
| `prefetchItem` | `(item: T, index: number) => VirtualListPrefetchHint \| void` | Native: returns `{ markdown, images, imageSize }` so rows about to scroll in have their Markdown parsed and images decoded. |
| `prefetchLookahead` | `number` | How many rows ahead of the visible range `prefetchItem` sees (6). |
| `onSelectItem` | `(item: T, index: number) => void` | Called when a row is selected; turns on the native selectable list on iOS and macOS. |
| `isItemSelectable` | `(item: T, index: number) => boolean` | Returns `false` for rows that cannot be selected, such as section headers. |
| `selectedKey` | `string \| null` | Key of the selected row. |
| `listStyle` | `'sidebar' \| 'plain'` | macOS selection table: `'sidebar'` (the default) insets and rounds the selection like a source list; `'plain'` selects edge to edge. |
| `header` / `footer` / `empty` | `ReactNode` | Content before the rows, after them, and in place of them when `items` is empty. |
| `refresh` | `{ refreshing: boolean; offset: number; onRefresh(): void }` | Pull to refresh. `offset` moves the spinner down, in points. |
| `onStartReached` / `onEndReached` | `() => void` | Called once each time the reader comes within half a viewport of an edge, for loading more. |
| `onRange` | `(range: { first: number; end: number }) => void` | Called when the visible range changes. |
| `onRowFrame` | `(index: number, frame: { x; y; width; height }) => void` | Reports each row's measured frame. |
| `scrollOffset` | `Value<number>` | A `one/values` value set on every scroll without a React render. |
| `onScrollOffsetChange` | `(offset: number) => void` | Called with the offset as it changes. |
| `keyboardDismissMode` | `'none' \| 'on-drag' \| 'interactive'` | How scrolling dismisses the keyboard. |
| `contentStyle` | `CSSProperties` | Style of the content that holds the rows. |
| `ref` | `Ref<VirtualListHandle>` | `scrollTo({ y, animated? })`, `scrollToEnd({ animated? })` and `scrollToIndex({ index, animated?, viewPosition?, viewOffset? })`. |

It also takes `Scroll`'s `style`, `bounces`, `contentInset`, `directionalLockEnabled`, `edgeEffects`, `onScroll`, `onViewportLayout`, `onContentLayout`, `scrollEventThrottle` and `onNativeHandle`.

The list's `onScroll` event includes `followingEnd`. Use it to show a Jump to Latest control while the reader is away from the end, and call `scrollToEnd` to return.

### Customize a list transition

`VirtualListMotion` accepts a policy for `prepend`, `append`, `insert`, `move`, `remove`, and `resize`. A `null` policy applies geometry and anchoring immediately. A policy can supply `layout` from `Values.timing`, `Values.spring`, or `Values.timeline`. It can also take a function that receives an abort signal and returns a progress Value and a completion promise. An optional `animate(element, signal)` runs a content effect alongside the list's placement and clipping.

Choose an item anchor when an intentional disclosure changes the row's size. `anchor="preserve"` holds the row's leading edge. `anchor="reveal"` keeps the heading visible while showing as much of the body as the viewport permits.

```tsx
<UI.VirtualList.ItemTransition layoutKey={expanded} anchor="reveal">
  <button aria-expanded={expanded} onClick={() => setExpanded(!expanded)}>
    Details
  </button>
  <UI.Presence outOfFlow>
    {expanded && <Details key="details" />}
  </UI.Presence>
</UI.VirtualList.ItemTransition>
```

`Presence outOfFlow` removes the details from layout immediately on close. The live content stays in its previous position, clipped to the row, until the row projection and any finite CSS or supplied `exit` effect settle and the content leaves.

## `UI.Scroll`

`UI.Scroll` is a native scroll view for content that is not a long list. It takes `axis`, `paging`, `snapOffsets`, `bounces`, `contentInset`, `keyboardDismissMode`, `refresh` and `onScroll`, and `scrollOffset` tracks the offset in a value without React renders:

```tsx fileName=components/ScrollPanel.tsx
import * as UI from 'one/ui'
import { useValue } from 'one/values'

export function ScrollPanel({ children }: { children: React.ReactNode }) {
  const scrollY = useValue(0)

  return (
    <UI.Scroll
      scrollOffset={scrollY}
      keyboardDismissMode="interactive"
      style={{ flex: 1 }}
    >
      {children}
    </UI.Scroll>
  )
}
```

On iOS, `deceleration="fast"` stops a flick sooner than the default, which suits carousels with `snapOffsets`.

## `UI.List`, `ListItem`, and `Swipeable`

For a short list, compose `UI.ListItem` rows, which have `Title` and `Subtitle` parts, and wrap a row in `UI.Swipeable` to reveal actions from its `leading` or `trailing` edge. On iOS the actions are UIKit's own swipe actions, and `ios={{ icon: 'archivebox.fill' }}` draws an action as an SF Symbol, with its text as the accessibility label.

```tsx fileName=components/InboxRow.tsx
import * as UI from 'one/ui'

export function InboxRow({
  title,
  preview,
  onArchive,
}: {
  title: string
  preview: string
  onArchive: () => void
}) {
  return (
    <UI.Swipeable.Root>
      <UI.ListItem.Root>
        <UI.ListItem.Title>{title}</UI.ListItem.Title>
        <UI.ListItem.Subtitle>{preview}</UI.ListItem.Subtitle>
      </UI.ListItem.Root>
      <UI.Swipeable.Actions edge="trailing">
        <UI.Swipeable.Action ios={{ icon: 'archivebox.fill' }} onAction={onArchive}>
          Archive
        </UI.Swipeable.Action>
      </UI.Swipeable.Actions>
    </UI.Swipeable.Root>
  )
}
```

## Related

- [Code and Diff](ui-code.md)
- [Dev tools, profiling, and concurrency](dev-tools.md)
- [iOS Lists and Forms](native/ios-lists.md)
