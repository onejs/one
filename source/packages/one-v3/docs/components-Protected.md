---
title: "<Protected />"
---

`<Protected />` hides screens behind a condition. While `guard` is `false`, the screens inside it are left out of the navigator: they are not rendered, do not appear in a tab bar, and a navigation to one is redirected. Use it for signed-in areas, feature flags or roles.

```tsx
import { Stack, Protected } from 'one'
import { useSession } from '~/features/auth/ctx'

export default function Layout() {
  const { session } = useSession()

  return (
    <Stack>
      <Stack.Screen name="login" options={{ title: 'Login' }} />
      <Stack.Screen name="index" options={{ title: 'Home' }} />
      <Protected guard={!!session}>
        <Stack.Screen name="dashboard" options={{ title: 'Dashboard' }} />
        <Stack.Screen name="settings" options={{ title: 'Settings' }} />
      </Protected>
    </Stack>
  )
}
```

With no `session`, navigating to `dashboard` or `settings` lands on the fallback screen instead.

## Where denied navigation goes

Set `redirectTo` to choose where a denied navigation goes. One replaces the entry, so the protected route is not left in history:

```tsx
<Stack>
  <Stack.Screen name="login" />
  <Protected guard={!!session} redirectTo="/login">
    <Stack.Screen name="dashboard" />
    <Stack.Screen name="settings" />
  </Protected>
</Stack>
```

The same happens when the guard turns `false` while a protected screen is showing. Without `redirectTo`, One goes to the navigator's `initialRouteName`, else its `index` screen, else its first remaining screen.

## Any navigator

`<Protected />` works in `Stack`, `Tabs`, `Drawer`, `Split` and `Navigator`. `Stack`, `Tabs`, `Drawer` and `Split` also export it as `Stack.Protected` and so on:

```tsx
import { Tabs, Protected } from 'one'

export default function TabLayout() {
  const { isAdmin } = useUser()

  return (
    <Tabs>
      <Tabs.Screen name="home" />
      <Tabs.Screen name="profile" />
      <Protected guard={isAdmin}>
        <Tabs.Screen name="admin" />
      </Protected>
    </Tabs>
  )
}
```

## Nested guards

A screen inside nested `<Protected />` is available only when every guard around it is `true`:

```tsx
<Stack>
  <Stack.Screen name="public" />
  <Protected guard={isLoggedIn}>
    <Stack.Screen name="dashboard" />
    <Protected guard={isPremium}>
      <Stack.Screen name="premium-features" />
    </Protected>
  </Protected>
</Stack>
```

## Protected or Redirect

Use `<Protected />` to remove some screens of a navigator, so they also leave its tab bar. Use [`<Redirect />`](components-Redirect.md) when a whole layout depends on a condition: the layout renders `<Redirect>` instead of its navigator. They combine:

```tsx
export default function AppLayout() {
  const { session, isLoading } = useSession()

  if (isLoading) return null
  if (!session) return <Redirect href="/login" />

  return (
    <Stack>
      <Stack.Screen name="index" />
      <Protected guard={session.role === 'admin'}>
        <Stack.Screen name="admin" />
      </Protected>
    </Stack>
  )
}
```

## Props

| Prop | Type | Description |
|------|------|-------------|
| `guard` | `boolean` | When `false`, the screens inside are unavailable |
| `redirectTo` | `string \| { pathname, params }` | Where a denied navigation goes. Defaults to the fallback above. |
| `children` | `ReactNode` | Screens, or more `<Protected />` elements |

## Related

- [Authentication](guides-authentication.md)
- [`<Stack />`](components-Stack.md)
- [`<Tabs />`](components-Tabs.md)
- [`<Redirect />`](components-Redirect.md)
