---
title: "Middlewares"
description: "Intercept server requests with hierarchical _middleware.ts chains for headers, logging, auth, and shared request context."
---

A `_middleware.ts` in any folder of `routes/` runs on the server around every page and API request below it.

<RouteTree
  routes={[
    {
      "name": "_layout.tsx",
      "description": "Root layout"
    },
    {
      "name": "_middleware.ts",
      "description": "Runs on every server request"
    },
    {
      "name": "index.tsx",
      "description": "Matches \"/\""
    },
    {
      "name": "api",
      "children": [
        {
          "name": "_middleware.ts",
          "description": "Runs on all /api/* requests"
        },
        {
          "name": "status+api.ts",
          "description": "Endpoint at /api/status"
        }
      ]
    }
  ]}
/>

Middleware runs from the root down to the most specific folder, and the response passes back up the chain.

## Basic usage

```ts fileName=routes/_middleware.ts
import { createMiddleware } from 'one'

export default createMiddleware(async ({ request, next }) => {
  const start = Date.now()
  const response = await next()
  const duration = Date.now() - start
  console.log(`${request.method} ${new URL(request.url).pathname} ${response?.status} (${duration}ms)`)
  return response
})
```

## Handler contract

| Argument | Type | Description |
| --- | --- | --- |
| `request` | `Request` | The incoming request. |
| `next` | `() => Promise<Response \| void \| null>` | Runs the next middleware or the route. |
| `context` | `MiddlewareContext` | A per-request object every middleware in the chain shares. |

Return a `Response` to answer without running the rest of the chain, return `await next()` to pass the request on (changing the response's headers if you like), or return `null` or `undefined` to continue.

## Adding CORS and security headers

```ts fileName=routes/api/_middleware.ts
import { createMiddleware, setResponseHeaders } from 'one'

export default createMiddleware(async ({ request, next }) => {
  setResponseHeaders((headers) => {
    headers.set('Access-Control-Allow-Origin', '*')
    headers.set('Access-Control-Allow-Methods', 'GET, POST, PUT, DELETE, OPTIONS')
    headers.set('Access-Control-Allow-Headers', 'Content-Type, Authorization')
  })

  if (request.method === 'OPTIONS') {
    return new Response(null, { status: 204 })
  }

  return await next()
})
```

Preflight `OPTIONS` requests behave the same in `one dev` and `one serve`.

### Content Security Policy

This policy allows what One's pages use from your own origin:

```ts fileName=routes/_middleware.ts
import { createMiddleware, setResponseHeaders } from 'one'

export default createMiddleware(async ({ next }) => {
  setResponseHeaders((headers) => {
    headers.set(
      'Content-Security-Policy',
      "default-src 'self'; script-src 'self' 'unsafe-inline' 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'",
    )
  })
  return await next()
})
```

- `'unsafe-inline'` in `script-src` lets the page run the inline scripts that start it. They hold the page's data, so a policy with hashes instead needs them for each response.
- `'unsafe-inline'` in `style-src` covers inline `<style>` tags and `style` attributes.
- `'wasm-unsafe-eval'` lets `UI.VirtualList`, gestures and the game APIs run WebAssembly. Without it, a page with a `UI.VirtualList` fails to render in the browser.

Add the other origins your app loads from, such as `connect-src` for an API or `img-src` for remote images.

## Shared context

`context` is a `Record<string, unknown>` that parent and child middleware share for one request. Values read back as `unknown`, so check them where you read them:

```ts fileName=routes/_middleware.ts
import { createMiddleware } from 'one'

export default createMiddleware(async ({ request, next, context }) => {
  context.requestId = crypto.randomUUID()
  context.userId = request.headers.get('x-user-id') ?? undefined
  return await next()
})
```

## Platform support and redirects

Middleware runs on Bun and Node (`one serve`), Cloudflare Workers and Vercel. It does not run while a static build renders (`one export`, or `+ssg` at build time), or on the device in a native app.

Use middleware for rewrites, security headers, logging and API guards. To protect SSR pages on both full loads and client navigation, use [loader redirects](guides-loader-redirects.md), which keep protected loader data on the server.
