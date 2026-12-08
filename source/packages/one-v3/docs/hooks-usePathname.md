---
title: usePathname
---

`usePathname()` returns the path of the screen it is called in, without the query or hash.

```tsx
import { usePathname } from 'one'

export default function CurrentPath() {
  const pathname = usePathname()
  // URL: /blog/hello-world?ref=twitter#comments
  // pathname: "/blog/hello-world"

  return <p>Current path: {pathname}</p>
}
```

Like [`useParams`](hooks-useParams.md), it stays bound to its screen: a screen under a pushed one keeps its own path. In a layout it returns the path of the route the layout is showing.

## Common uses

### Active link styling

```tsx
import { usePathname, Link } from 'one'

function NavLink({ href, children }) {
  const pathname = usePathname()
  const isActive = pathname === href

  return (
    <Link
      href={href}
      style={{ fontWeight: isActive ? 'bold' : 'normal' }}
    >
      {children}
    </Link>
  )
}
```

### Conditional rendering

```tsx
import { Slot, usePathname } from 'one'

export default function Layout() {
  const pathname = usePathname()
  const showSidebar = !pathname.startsWith('/auth')

  return (
    <div>
      {showSidebar && <Sidebar />}
      <Slot />
    </div>
  )
}
```

### Analytics

```tsx
function PageTracker() {
  const pathname = usePathname()

  useEffect(() => {
    analytics.trackPageView(pathname)
  }, [pathname])

  return null
}
```

For the query and path parameters, use [useParams](hooks-useParams.md), [useActiveParams](hooks-useActiveParams.md) or [useSearchParams](hooks-useSearchParams.md). Inside persistent sidebars, `<Split>` lists, or tab bars, use [`useRouteValues`](hooks-useRouteValues.md) with `useDerive` and `useCurrent` so only the affected rows re-render on navigation.

## Related

- [useRouteValues](hooks-useRouteValues.md): active pathname, href, and params as reactive `one/values` signals
- [useParams](hooks-useParams.md): URL parameters
- [useSegments](hooks-useSegments.md): the route as an array of segments
- [useActiveParams](hooks-useActiveParams.md): the active route's parameters
