---
title: useRouteValues
description: "Read the active route's pathname, href, and params as reactive one/values signals without re-rendering containers."
---

`useRouteValues()` returns the active route's `pathname`, `href`, and `params` as read-only [`one/values`](styling.md#reactive-values) signals. Calling `useRouteValues()` never subscribes the caller to React re-renders on navigation; derive a narrow boolean or value at each leaf with `useDerive` and read it with `useCurrent`.

```tsx fileName=components/SidebarNav.tsx
import { Link, useRouteValues, type Href } from 'one'
import { useCurrent, useDerive } from 'one/values'
import { memo } from 'react'

const SidebarItem = memo(function SidebarItem({
  href,
  label,
}: {
  href: Href
  label: string
}) {
  const { pathname } = useRouteValues()
  const active = useCurrent(useDerive(() => pathname.get() === href, [pathname, href]))

  return (
    <Link href={href} style={{ fontWeight: active ? 600 : 400 }}>
      {label}
    </Link>
  )
})

export function SidebarNav({ items }: { items: readonly { href: Href; label: string }[] }) {
  return (
    <nav style={{ display: 'flex', flexDirection: 'column', gap: 4 }}>
      {items.map((item) => (
        <SidebarItem key={String(item.href)} href={item.href} label={item.label} />
      ))}
    </nav>
  )
}
```

When navigating from one item to another inside a `<Split>` or persistent sidebar, the sidebar container stays at zero renders and only the two rows whose boolean flips re-render.

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `pathname` | `Value<string>` | Active route pathname without query or hash. Unchanged on query-only updates. |
| `href` | `Value<string>` | Active route full href including query string. |
| `params` | `Value<RouteParams>` | Active route path and query parameters. Only updates when parameter values change. |

All three values update atomically in a single `Values.batch` on each route commit, so derived signals that read more than one field never observe torn state. The returned signals are read-only.

## Matching a dynamic parameter

Derive from `params` when each row matches a dynamic segment such as `[id]`:

```tsx fileName=components/ChatRow.tsx
import { useRouteValues } from 'one'
import { useCurrent, useDerive } from 'one/values'
import { memo } from 'react'

export const ChatRow = memo(function ChatRow({ id, title }: { id: string; title: string }) {
  const { params } = useRouteValues()
  const selected = useCurrent(useDerive(() => params.get().id === id, [params, id]))

  return <div data-selected={selected ? 'true' : undefined}>{title}</div>
})
```

## Choosing between route hooks

| Hook | Re-renders when | Best for |
| --- | --- | --- |
| [`usePathname`](hooks-usePathname.md) | Screen's pathname changes | Leaf components and simple headers |
| [`useParams`](hooks-useParams.md) | Mounted screen's params change | Page components bound to their own screen |
| [`useActiveParams`](hooks-useActiveParams.md) | Any active route param changes | Breadcrumbs and global route trackers |
| `useRouteValues` | Never (only leaf `useCurrent` readers) | Sidebars, `<Split>` lists, tab bars, and scrubbed selections |

## Related

- [usePathname](hooks-usePathname.md): string pathname for the calling screen
- [useActiveParams](hooks-useActiveParams.md): active route parameters as a plain object
- [useWindowValues](hooks-useWindowValues.md): window dimensions as reactive `one/values`
- [Background workers and profiling](guides-background-and-profiling.md): keeping sidebars and lists at zero extra renders
