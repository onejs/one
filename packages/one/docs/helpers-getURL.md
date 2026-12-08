---
title: getURL
---

`getURL()` returns the origin the app runs at, with no trailing slash.

```tsx
import { getURL } from 'one'

const itemsURL = `${getURL()}/api/items`
```

| Runs in | Returns |
| --- | --- |
| Browser | `window.location.origin` |
| Server under `one dev` | the dev server's origin, `http://127.0.0.1:3000` by default |
| Server in production | `process.env.ONE_SERVER_URL`, else `http://localhost` |
| Native | the active native application context, else `ONE_SERVER_URL`, else `http://one-server.example.com` |

Set `ONE_SERVER_URL` on your production server to its public origin, with no trailing slash. Setting it before `one dev` overrides the dev server's origin.

## Hosting a native application

A native host that runs one application at a time can set that application's
server URL before evaluating its modules. Both applications must share the same
`one` module instance. Native `getURL()` calls, including calls in module
initializers, return the active context's URL until cleanup. Web and server
`getURL()` are unaffected.

```tsx
import { setNativeApplicationContext } from 'one'

const cleanup = setNativeApplicationContext({ serverURL: 'https://guest.example.com' })
try {
  // evaluate and mount the guest with the context already active
  evaluateAndMountGuest()
} catch (error) {
  cleanup()
  throw error
}

// on exit or before evaluating a reload:
unmountAndStopGuest()
cleanup()
```

`serverURL` must be an absolute HTTP(S) URL without a query or fragment.
Trailing slashes are removed. A second activation throws until the first context
is cleaned up. Cleanup is safe to call more than once, and an old cleanup cannot
clear a later application's context.

The host must unmount its own root and stop its application work before activation,
then unmount the guest and stop its work before cleanup. The context is one URL for
the whole runtime: it does not isolate concurrent roots, background tasks, captured
URLs, authentication, data clients or router state. Dispose application-owned
clients and subscriptions when stopping the application. Cleanup cannot change a
URL a module has already captured, so a reload must evaluate fresh guest modules.
