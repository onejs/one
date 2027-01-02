---
title: "Authentication"
description: "Protect One routes with SSR loader redirects, API middleware, One.Passkeys, One.SecureStore, and Better Auth or your own provider."
---

One has no user database or auth provider of its own. Use your auth backend (Better Auth, OAuth or your own sessions) with SSR loaders, `_middleware.ts`, `<Protected />`, `One.Passkeys`, `One.Auth.Apple` and `One.SecureStore`.

## Server-side route protection

To protect a page, check the session in an `+ssr` route's `loader` and `throw redirect('/login')`. The loader runs on the server for direct visits and client navigation alike, so a signed-out user never receives the protected data. See [Loader redirects](guides-loader-redirects.md).

```tsx fileName=routes/dashboard+ssr.tsx
import { redirect, useLoader, type LoaderProps } from 'one'
import { getSessionFromRequest } from '~/lib/auth.server'

export async function loader({ request }: LoaderProps) {
  const session = await getSessionFromRequest(request)
  if (!session) {
    throw redirect('/login')
  }
  return { user: session.user }
}

export default function Dashboard() {
  const { user } = useLoader(loader)
  return (
    <main style={{ padding: 24 }}>
      <h1>Welcome, {user.name}</h1>
    </main>
  )
}
```

## Protecting API routes with `_middleware.ts`

A `_middleware.ts` in `routes/api/` checks bearer tokens or session cookies before any endpoint runs:

```ts fileName=routes/api/_middleware.ts
import { createMiddleware } from 'one'
import { verifyToken } from '~/lib/auth.server'

export default createMiddleware(async ({ request, next, context }) => {
  const token = request.headers.get('authorization')?.replace(/^Bearer\s+/i, '')
  if (!token) {
    return Response.json({ error: 'Unauthorized' }, { status: 401 })
  }
  const user = await verifyToken(token)
  if (!user) {
    return Response.json({ error: 'Invalid token' }, { status: 401 })
  }
  context.user = user
  return await next()
})
```

## Native sign-in with Passkeys and Sign in with Apple

`One.Passkeys` uses WebAuthn on the web, ASAuthorization on iOS and macOS, and Credential Manager on Android 14 and later. `One.Auth.Apple` is Sign in with Apple on iOS:

```tsx fileName=components/PasskeySignIn.tsx
import { One, type PasskeyRequestOptions } from 'one'
import * as UI from 'one/ui'

export function PasskeySignIn({
  request,
  onSignedIn,
}: {
  request: PasskeyRequestOptions
  onSignedIn: (credential: unknown) => void
}) {
  async function handleSignIn() {
    if (!(await One.Passkeys.isAvailable())) return
    const credential = await One.Passkeys.get(request)
    if (credential) onSignedIn(credential)
  }

  return (
    <UI.Button onClick={() => void handleSignIn()}>
      Sign in with passkey
    </UI.Button>
  )
}
```

## Token storage across platforms

- **Web**: use `HttpOnly`, `Secure`, `SameSite=Lax` cookies set by `+api.ts` auth endpoints or SSR loaders.
- **iOS, macOS, Android and Linux** can keep session tokens in [`One.SecureStore`](native/secure-store.md). It uses the Apple Keychain, a key in the Android Keystore or the Linux keyring. Keep ordinary preferences in `One.Storage`.
- **Android** apps can use `requireAuthentication: true` with asynchronous SecureStore calls to require biometrics. Deleting an item does not prompt.
- **iOS and macOS** apps can use [`One.ProtectedStore`](native/protected-store.md) to require biometrics or a device passcode for reads and changes.

## Authenticated WebSockets

In a native app, pass headers as the second argument of `WebSocket`. They are sent with the request that opens the connection, so the server can check them before accepting it.

```ts
const socket = new WebSocket('wss://chat.example.com/room/42', {
  headers: { Authorization: `Bearer ${token}` },
  protocols: ['chat'],
})
```

Browsers accept only protocols there and throw when given headers. On the web, use a session cookie or a short-lived token in the URL. A native app sends no `Origin` header unless you add one, and a redirect fails the connection.

## Declarative client guards

In stacks and tabs, wrap signed-in screens in `<Protected guard={Boolean(session)}>`, so they do not exist in the navigator for a signed-out user:

```tsx fileName=routes/(app)/_layout.tsx
import { Protected, Stack } from 'one'
import { useSession } from '~/lib/session'

export default function AppLayout() {
  const { session, isLoading } = useSession()
  if (isLoading) return null

  return (
    <Stack>
      <Stack.Screen name="index" options={{ title: 'Home' }} />
      <Protected guard={Boolean(session)}>
        <Stack.Screen name="settings" options={{ title: 'Settings' }} />
      </Protected>
    </Stack>
  )
}
```

To redirect from a layout or the login screen, render `<Redirect href="/login" />` instead of calling `router.replace()` in a `useEffect`. It replaces the route only while its screen is focused, so a screen kept mounted in the background does not redirect.
