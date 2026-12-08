---
title: "Loader redirects"
description: "Redirect unauthorized or moved routes server-side in loaders across direct visits, client navigation, and native apps."
---

`redirect()` in a loader stops it before protected data reaches the client. The redirect works the same for a direct page load, a client navigation and a native app.

## Basic usage

Use an `+ssr.tsx` route, whose loader runs on every request and sees its cookies and headers:

```tsx fileName=routes/dashboard+ssr.tsx
import { redirect, useLoader, type LoaderProps } from 'one'

export async function loader({ request }: LoaderProps) {
  const session = await getSession(request)
  if (!session) {
    throw redirect('/login')
  }
  return { user: session.user }
}

export default function Dashboard() {
  const { user } = useLoader(loader)
  return <p>Welcome, {user.name}</p>
}
```

`throw redirect('/login')` and `return redirect('/login')` both work. Throwing also keeps the redirect out of the loader's return type.

## How redirects work per surface

| Surface | Behavior |
| --- | --- |
| Direct page load | The server answers with a 302, or the status you pass, without rendering the page. |
| Client navigation | The client fetches loader data as a module, so the server sends the redirect target in that module instead of a 302. The router replaces the history entry with the target before the protected screen renders. |
| Native apps | The app fetches the same loader from `ONE_SERVER_URL`, reads the redirect, and replaces the route before the protected screen mounts. |

## Sharing an auth helper across routes

Put the session check in a server module and call it first in each protected loader:

```ts fileName=lib/auth.server.ts
import { redirect, type LoaderProps } from 'one'

export async function requireAuth(request: LoaderProps['request']) {
  const session = await getSession(request)
  if (!session) {
    throw redirect('/login')
  }
  return session
}
```

```tsx fileName=routes/settings+ssr.tsx
import { useLoader, type LoaderProps } from 'one'
import { requireAuth } from '~/lib/auth.server'

export async function loader({ request }: LoaderProps) {
  const session = await requireAuth(request)
  return { prefs: await getUserPreferences(session.userId) }
}

export default function Settings() {
  const { prefs } = useLoader(loader)
  return <PreferencesForm defaults={prefs} />
}
```

## Status codes

The second argument sets the status: 301, 302 (the default), 303, 307 or 308. Any other value throws.

```ts
import { redirect } from 'one'

throw redirect('/login') // 302 temporary redirect (default)
throw redirect('/new-path', 301) // 301 permanent redirect
throw redirect('/login', 307) // 307 temporary redirect preserving HTTP method
```

## Render mode behavior

| Render mode | When the loader runs | Good for auth checks? |
| --- | --- | --- |
| `+ssr` | Every request | Yes (reads request cookies and headers) |
| `+spa` | On the server for each client load or navigation, without `request` | No (no cookies or headers) |
| `+ssg` | Once at build time | No (no per-request user context) |

## Combining with `<Protected />` and middleware

| Mechanism | Role | Platform |
| --- | --- | --- |
| **Loader `redirect()`** | Keeps protected loader data off the client | Web and native |
| **`<Protected />`** | Removes screens the user may not see from stacks and tabs | Web and native |
| **`<Redirect />`** | Redirects on the client when it renders | Web and native |
| **`_middleware.ts`** | Guards `+api.ts` routes and rewrites URLs | Web server |

For full sign-in flows, passkeys, and token storage, see [Authentication and passkeys](guides-authentication.md).

## Related

- [redirect helper](helpers-redirect.md)
- [Loaders](routing-loader.md)
- [Middlewares](routing-middlewares.md)
- [Protected](components-Protected.md)
