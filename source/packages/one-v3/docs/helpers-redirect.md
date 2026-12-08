---
title: redirect
---

`redirect(path, status?)` sends the user to `path`. `path` is a route string or a `{ pathname, params }` object, and `status` defaults to `302`.

```tsx
import { redirect } from 'one'

export function redirectToLogin() {
  return redirect('/login')
}
```

On the server, including in loaders, it returns a `Response` with that status and a `Location` header holding the path as given. `status` must be 301, 302, 303, 307 or 308; anything else throws a `RangeError`. In the browser and on native it calls `router.navigate(path)` and returns `undefined`.

## In loaders

Throw or return `redirect()` from a loader to protect a route. The protected page never renders and none of its data reaches the client.

```tsx fileName=app/dashboard+ssr.tsx
import { redirect, useLoader } from 'one'
import type { LoaderProps } from 'one'

export function loader({ request }: LoaderProps) {
  const session = getSession(request)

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

`throw` and `return` behave the same; `throw` also works from a helper the loader calls.

On a full page load the server answers with the redirect status. On client-side navigation the client fetches the loader result as a JavaScript module, and a raw 3xx there would be followed silently by the browser's module loader. So:

1. The server turns the redirect into a loader module that holds only the target path and status.
2. The client reads it before navigating or rendering anything.
3. The client goes to the target instead, with the same push or replace, so the protected page never appears and never enters history.

## Related

- [Loaders](routing-loader.md)
- [Authentication](guides-authentication.md)
