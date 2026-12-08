---
title: "<Slot />"
---

`<Slot />` renders the child route of a `_layout.tsx`. Unlike `<Stack>`, `<Tabs>` or `<Drawer>`, it adds no navigator: it renders the matched child and nothing else.

```tsx
import { Slot } from 'one'

export default function Layout() {
  return <Slot />
}
```

Layouts receive no props. Render `<Slot />` where the child route belongs.

## Intercepting routes with NamedSlot

On web, a route can open inside the current page instead of replacing it, such as a photo opening as a modal over a feed. Put the intercepting route in an `@name` folder next to the layout, under a folder that names the target route:

| Folder prefix | Intercepts the route |
| --- | --- |
| `(.)` | at the same level |
| `(..)` | one level up (repeat for more: `(..)(..)`) |
| `(...)` | from the routes root |

For example, `routes/feed/@modal/(.)photo/[id].tsx` intercepts `/feed/photo/5` when it is opened from a page under `routes/feed/`. Render the slot in that folder's layout:

```tsx fileName=routes/feed/_layout.tsx
import { NamedSlot, Slot } from 'one'

export default function FeedLayout() {
  return (
    <>
      <Slot />
      <NamedSlot name="modal" />
    </>
  )
}
```

`<NamedSlot name="modal">` renders the intercepting route while the interception is active and its own children otherwise. The underlying page stays rendered by `<Slot />`. Loading `/feed/photo/5` directly, or reloading while intercepted, renders the full `photo/[id]` route instead. Native apps do not intercept; they navigate to the full route.

`layoutContextKey` limits a `NamedSlot` to one layout when the same slot name could render in several.

### Closing an intercepted route

`closeIntercept()` goes back if the current entry came from an interception and returns `true`; otherwise it does nothing and returns `false`. Fall back to your own navigation when it returns `false`:

```tsx
import { closeIntercept, router } from 'one'

function CloseButton() {
  return (
    <button
      onClick={() => {
        if (!closeIntercept()) void router.replace('/feed')
      }}
    >
      Close
    </button>
  )
}
```

`isInterceptedNavigation()` returns whether the current history entry came from an interception.
