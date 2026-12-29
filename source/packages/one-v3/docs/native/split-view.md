---
title: Split
description: Sidebar, content, and detail columns from one layout, with UISplitViewController on iOS
---

`Split` is a layout navigator that shows routes side by side: a sidebar, an
optional content column, and a detail stack. On iPad it is a native
`UISplitViewController`, on macOS a native split view, and on the web a
column layout. In a compact window it collapses to a single stack, so the
same routes push and pop on a phone. Folding or resizing keeps the
sidebar mounted on iOS, with its scroll position and state.

## Usage

Name the sidebar and content routes. Every other route opens in the detail
column:

```tsx fileName=app/_layout.tsx
import { Split } from 'one'

export default function Layout() {
  return <Split sidebar="index" content="inbox" sidebarWidth={{ ideal: 280 }} />
}
```

Links from the sidebar or content column replace the detail column instead of
pushing over the sidebar. `useScreen().split` holds the column state:

```tsx fileName=app/index.tsx
import { Link, useScreen } from 'one'

export default function Sidebar() {
  const { split } = useScreen()
  return (
    <nav>
      <Link href="/inbox">Inbox</Link>
      {split && !split.collapsed && (
        <button type="button" onClick={split.toggleSidebar}>
          Hide sidebar
        </button>
      )}
    </nav>
  )
}
```

## Props

| Prop | Type | Description |
| --- | --- | --- |
| `sidebar` | `string \| string[]` | Routes shown in the sidebar column. Defaults to `index`. |
| `content` | `string` | Route shown in the middle column. Omit it for two columns. |
| `sidebarWidth` | `{ min?: number; ideal: number; max?: number }` | Sidebar width in points. |
| `defaultColumnVisibility` | `'automatic' \| 'all' \| 'doubleColumn' \| 'detailOnly'` | Initial visible columns. |
| `columnVisibility` | same as above | Controlled visible columns. On iOS the system's sidebar button is left out, so add your own to a column's toolbar. |
| `onColumnVisibilityChange` | `(visibility) => void` | Called when the visible columns change. |
| `preferredCompactColumn` | `'sidebar' \| 'content' \| 'detail'` | Column shown first when collapsed. Defaults to `sidebar`. |

`Split` also takes the props every layout navigator takes, such as
`initialRouteName` and `screenOptions`. `Split.Screen` and `screenOptions` take the
[`<Stack />`](../components-Stack.md) options, since the detail column is a native stack.

## useScreen().split

| Field | Description |
| --- | --- |
| `collapsed` | `true` when the window is compact and the columns share one stack. |
| `columnVisibility` | The visible columns. |
| `setColumnVisibility(visibility)` | Shows the given columns. |
| `toggleSidebar()` | Hides or shows the sidebar. |
