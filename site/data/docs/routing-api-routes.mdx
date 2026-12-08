---
title: "API Routes"
description: "Build Web-standard HTTP endpoints with +api.ts files, typed createAPIRoute handlers, dynamic params, and Cloudflare Worker bindings."
---

A file in `routes/` ending in `+api.ts`, or any file in a folder whose name ends in `+api` (`api+api/users.ts` serves `/api/users`), is an HTTP endpoint that takes a Web `Request` and returns a `Response`.

```ts fileName=routes/api/status+api.ts
import { createAPIRoute } from 'one'

export const GET = createAPIRoute(() => Response.json({ ready: true }))
```

## HTTP methods

Export a handler named for each method the endpoint supports (`GET`, `POST`, `PUT`, `PATCH`, `DELETE`, `HEAD`, `OPTIONS`), or a `default` function for every method.

```ts fileName=routes/api/items+api.ts
export function GET() {
  return Response.json({ items: [] })
}

export async function POST(request: Request) {
  const body: unknown = await request.json()
  const name =
    typeof body === 'object' && body !== null && 'name' in body && typeof body.name === 'string'
      ? body.name
      : undefined
  if (!name) {
    return Response.json({ error: 'name required' }, { status: 400 })
  }
  return Response.json({ id: crypto.randomUUID(), name }, { status: 201 })
}

export function OPTIONS(request: Request) {
  return new Response(null, {
    status: 204,
    headers: {
      'access-control-allow-origin': request.headers.get('origin') ?? '*',
      'access-control-allow-methods': 'GET, POST, OPTIONS',
    },
  })
}
```

A request for a method with no handler and no default export gets `405 Method Not Allowed`, with an `Allow` header listing the methods that exist. Dispatch and middleware behave the same in `one dev`, `one serve`, Cloudflare Workers and Vercel.

## Dynamic parameters and typed handlers

Dynamic segment values arrive in the second argument. `createAPIRoute<'/api/users/[id]'>` types `params` from `routes.d.ts`:

```ts fileName=routes/api/users/[id]+api.ts
import { createAPIRoute } from 'one'

export const GET = createAPIRoute<'/api/users/[id]'>((_request, { params }) => {
  return Response.json({ id: params.id })
})
```

A catch-all (`[...path]+api.ts`) gives `params.path` as a `string[]`. For a handler without route types, type the function as `Endpoint` from `one`.

## Reading requests and building responses

- **Body**: `await request.json()`, `await request.formData()`, `await request.text()`, `await request.arrayBuffer()`
- **Query string**: `new URL(request.url).searchParams.get('page')`
- **Headers**: `request.headers.get('authorization')`
- **Redirects**: `return redirect('/api/v2/items')` or `Response.redirect(url, 302)`
- **Custom headers**: `new Response(body, { status: 200, headers: { 'Cache-Control': 'public, max-age=3600' } })`

## Cloudflare Worker runtime

On Cloudflare (`web.deploy: 'cloudflare'`), the second argument carries `worker`, with the `env` bindings (KV, D1, R2, Durable Objects, secrets) and `executionCtx.waitUntil`:

```ts fileName=routes/api/track+api.ts
import { createAPIRoute } from 'one'

export const POST = createAPIRoute(async (request, { worker }) => {
  const payload = await request.json()
  worker?.executionCtx?.waitUntil(
    fetch('https://analytics.example.com/ingest', {
      method: 'POST',
      body: JSON.stringify(payload),
    }),
  )
  return Response.json({ ok: true })
})
```

On Bun, Node and in `one dev`, `worker` is `undefined`, so optional chaining keeps the handler portable.
