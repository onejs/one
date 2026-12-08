---
title: "<ScrollBehavior />"
---

On web, One manages window scroll on navigation the way a browser does for full page loads. `<ScrollBehavior />` changes that for the whole app. Without it, the defaults apply:

- **New navigation**: scrolls to the element named by the URL hash, or to the top.
- **Back and forward**: restores the scroll position the entry had.
- **First load**: leaves scroll alone, except for scrolling to the hash target.

Positions are kept in memory for the life of the page, so a reload starts at the top.

## Usage

```tsx fileName=app/_layout.tsx
import { ScrollBehavior, Slot } from 'one'

export default function Layout() {
  return (
    <>
      <ScrollBehavior disable="restore" />
      <Slot />
    </>
  )
}
```

## Props

| Prop | Type | Default | Description |
| --- | --- | --- | --- |
| `disable` | `boolean \| 'restore'` | `false` | `true` turns off scrolling on every navigation after the first load. `'restore'` turns off only back and forward restoration; those navigations then leave scroll where it is. |

If several `<ScrollBehavior>` are mounted, the last one mounted wins.

## Per navigation

Pass `scroll: false` to keep the current scroll position for one navigation:

```tsx
import { useRouter } from 'one'

function MyComponent() {
  const router = useRouter()

  return (
    <button onClick={() => router.push('/next-page', { scroll: false })}>
      Navigate without scrolling
    </button>
  )
}
```

`<Link scroll={false}>` does the same.

## Scroll groups

[`useScrollGroup(path)`](hooks-useScrollGroup.md) makes the routes under `path` share one scroll position, so moving between them keeps the page where it was instead of scrolling to the top:

```tsx fileName=app/dashboard/_layout.tsx
import { Slot, useScrollGroup } from 'one'

export default function DashboardLayout() {
  useScrollGroup('/dashboard')

  return (
    <div>
      <Sidebar />
      <main>
        <Slot />
      </main>
    </div>
  )
}
```

## Platforms

`<ScrollBehavior>` and scroll groups affect web window scrolling only. On native, each screen keeps its own scroll views, so there is nothing to restore.

## Related

- [`<Link />`](components-Link.md)
- [`useRouter`](hooks-useRouter.md)
- [`useScrollGroup`](hooks-useScrollGroup.md)
