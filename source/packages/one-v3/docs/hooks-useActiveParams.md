---
title: useActiveParams
---

`useActiveParams()` returns the parameters of the active route, wherever it is called. It updates on every navigation, even in a screen that is not focused.

[`useParams`](hooks-useParams.md) instead returns the parameters of the screen it is called in. Use `useActiveParams` for analytics, global UI and anything else that follows the current route.

## Usage

```tsx
import { useActiveParams } from 'one'

export default function AnalyticsTracker() {
  const params = useActiveParams()

  useEffect(() => {
    analytics.track('page_view', params)
  }, [params])

  return null
}
```

## Comparison

```tsx
// Stack: /home -> /users/123 -> /users/123/edit?tab=email
// Focused screen: /users/123/edit

// In the /users/123 screen, under the focused one:
useParams()        // { id: '123' }, unchanged
useActiveParams()  // { id: '123', tab: 'email' }, follows every navigation

// In the /users/123/edit screen:
useParams()        // { id: '123', tab: 'email' }
useActiveParams()  // { id: '123', tab: 'email' }
```

Because it changes on every navigation, `useActiveParams` re-renders more often than `useParams`. For persistent sidebars or lists that only need to highlight one matching item, prefer [`useRouteValues`](hooks-useRouteValues.md) with `useDerive` and `useCurrent`.

## Example: breadcrumbs

```tsx
import { useActiveParams, usePathname } from 'one'

function Breadcrumbs() {
  const pathname = usePathname()
  const params = useActiveParams<{ id?: string }>()

  return (
    <nav>
      <span>{pathname}</span>
      {params.id && <span> - ID: {params.id}</span>}
    </nav>
  )
}
```

`useGlobalSearchParams` is the same hook under another name.

## Related

- [useRouteValues](hooks-useRouteValues.md): active pathname, href, and params as reactive `one/values` signals
- [useParams](hooks-useParams.md): the calling screen's parameters
- [usePathname](hooks-usePathname.md): the path alone
