---
title: useScrollGroup
---

`useScrollGroup(path?)` makes the routes under `path` share one scroll position on web. Moving between two of them keeps the window where it was instead of scrolling to the top, for example between the sections of a dashboard.

## Usage

Call it in a layout with the layout's path:

```tsx
// app/dashboard/_layout.tsx
import { useScrollGroup, Slot } from 'one'

export default function DashboardLayout() {
  useScrollGroup('/dashboard')

  return (
    <div>
      <nav>Dashboard navigation</nav>
      <Slot />
    </div>
  )
}
```

Navigating between `/dashboard/overview`, `/dashboard/settings` and `/dashboard/reports` now keeps the scroll position.

The group covers `path` and every path under it. When groups nest, the longest matching path wins. Without an argument, the group is the current screen's pathname, which in a layout is the full path of the route it shows (such as `/dashboard/overview`), so pass the layout's path explicitly.

## Per navigation

Pass `scrollGroup` to a navigation to restore a group's position for that one navigation:

```tsx
import { useRouter } from 'one'

function MyComponent() {
  const router = useRouter()

  const goToSettings = () => {
    router.navigate('/dashboard/settings', {
      scrollGroup: '/dashboard'
    })
  }

  return <button onClick={goToSettings}>Go to Settings</button>
}
```

## How it works

1. Before a navigation, One saves the window's scroll position under the group of the page you are leaving.
2. After it, if the new page is in that same group, One scrolls to the saved position.
3. Otherwise the [usual rules](components-ScrollBehavior.md) apply: back and forward restore, a new navigation goes to the hash or the top.

## Platforms

Scroll groups affect web window scrolling only. On native the hook does nothing, since each screen keeps its own scroll views.

## Type

```tsx
function useScrollGroup(groupPath?: string): void
```

| Parameter | Type | Description |
| --- | --- | --- |
| `groupPath` | `string` (optional) | The path the group covers. Defaults to the current screen's pathname. |
