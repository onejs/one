---
title: useSegments
---

`useSegments()` returns the route as an array of segments taken from its file path, not from the URL. Route groups such as `(auth)` are included and dynamic segments stay as `[id]`.

```tsx
import { useSegments } from 'one'

// File: app/users/[id]/settings.tsx
// URL: /users/123/settings

export default function SettingsPage() {
  const segments = useSegments()
  // Returns: ['users', '[id]', 'settings']
  // Note: Returns '[id]' not '123'

  return <p>Route: /{segments.join('/')}</p>
}
```

## When to use

Use it to know which route file is showing: which section of the app is active, whether a guard applies, or to build breadcrumbs. For the URL values, use [usePathname](hooks-usePathname.md) or [useParams](hooks-useParams.md).

## TypeScript

Pass a type to narrow the result:

```tsx
// Given file structure:
// app/
//   settings.tsx
//   [user]/
//     index.tsx
//     followers.tsx

type AppSegments =
  | ['settings']
  | ['[user]']
  | ['[user]', 'followers']

function RouteHandler() {
  const segments = useSegments<AppSegments>()

  if (segments[0] === 'settings') {
    return <SettingsPage />
  }

  if (segments[0] === '[user]') {
    if (segments[1] === 'followers') {
      return <FollowersPage />
    }
    return <UserPage />
  }
}
```

## Examples

### Auth guard

```tsx
function AuthGuard({ children }) {
  const segments = useSegments()
  const { user } = useAuth()

  const inAuthGroup = segments[0] === '(auth)'

  useEffect(() => {
    if (!user && !inAuthGroup) {
      router.replace('/login')
    } else if (user && inAuthGroup) {
      router.replace('/')
    }
  }, [user, inAuthGroup])

  return children
}
```

### Tab highlighting

```tsx
function TabBar() {
  const segments = useSegments()
  const activeTab = segments[0]

  return (
    <div>
      <Tab active={activeTab === 'home'} href="/home">Home</Tab>
      <Tab active={activeTab === 'search'} href="/search">Search</Tab>
      <Tab active={activeTab === 'profile'} href="/profile">Profile</Tab>
    </div>
  )
}
```

## Segments vs pathname

| Hook | Returns | Use Case |
|------|---------|----------|
| `useSegments()` | `['users', '[id]']` | Route matching, guards |
| `usePathname()` | `'/users/123'` | Display, analytics |

## Related

- [usePathname](hooks-usePathname.md): the path as a string
- [useParams](hooks-useParams.md): the values of dynamic segments
