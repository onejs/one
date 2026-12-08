---
title: "<Redirect />"
---

`<Redirect />` replaces the current route with another one. Render it conditionally, for example from a layout that requires a signed-in user.

## Usage

```tsx
import { Redirect } from 'one'

export default function ProtectedPage() {
  const { user } = useAuth()

  if (!user) {
    return <Redirect href="/login" />
  }

  return <Dashboard user={user} />
}
```

## Props

| Prop | Type | Description |
| --- | --- | --- |
| `href` | `string \| { pathname, params }` | Where to go. |

## Behavior

`<Redirect>` renders nothing. In an effect it calls `router.replace(href)`, so the redirecting route does not stay in history. It runs only while its screen is focused: in a background tab or a screen under a pushed one, it waits until that screen is focused again.

A navigation that starts while another is still loading supersedes it, so a guard that remounts `<Redirect>` several times while auth state settles does not stack navigations. You don't need a hand-written `useEffect` redirect in layout guards.

To redirect before rendering, return [`redirect()`](helpers-redirect.md) from a loader.
