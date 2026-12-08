---
title: setResponseHeaders
---

`setResponseHeaders(update)` changes the headers of the response to the current request. Call it from a loader, an API route or middleware.

```tsx
import { setResponseHeaders } from 'one'

await setResponseHeaders((headers) => {
  headers.set('X-Custom-Header', 'value')
})
```

`update` receives a standard [Headers](https://developer.mozilla.org/en-US/docs/Web/API/Headers) object shared by the whole request, so every call adds to the same set. When the response is sent, each header you set replaces a header of the same name on the response, and each `Set-Cookie` you append is added alongside the response's own.

## Caching and ISR

Set cache headers in a loader for CDN caching and [Incremental Static Regeneration](guides-isr.md):

```tsx fileName=app/blog/[slug]+ssr.tsx
import { setResponseHeaders, useLoader } from 'one'

export async function loader({ params }) {
  await setResponseHeaders((headers) => {
    headers.set('Cache-Control', 'public, s-maxage=3600, stale-while-revalidate=86400')
  })

  const post = await fetchPost(params.slug)
  return { post }
}

export default function BlogPost() {
  const { post } = useLoader(loader)
  return <article>{post.content}</article>
}
```

Common `Cache-Control` values:

- `s-maxage=3600`: the CDN caches for an hour
- `stale-while-revalidate=86400`: the CDN serves a stale copy for up to a day while it revalidates
- `max-age=0, must-revalidate`: always revalidate with the origin
- `private, no-store`: never cache, for user-specific responses

`stale-while-revalidate` needs CDN support (Vercel, CloudFront, Fastly). Cloudflare does not support it.

## Cookies

```tsx fileName=app/auth/login+api.ts
import { setResponseHeaders } from 'one'

export async function POST(request: Request) {
  const { token } = await authenticateUser(request)

  await setResponseHeaders((headers) => {
    headers.append('Set-Cookie', `session=${token}; HttpOnly; Secure; SameSite=Strict; Path=/`)
  })

  return Response.json({ success: true })
}
```

## In middleware

```tsx fileName=app/_middleware.ts
import { createMiddleware, setResponseHeaders } from 'one'

export default createMiddleware(async () => {
  await setResponseHeaders((headers) => {
    headers.set('X-Request-Id', crypto.randomUUID())
  })
})
```

## Where it works

- Server only. In the browser it throws; on native it does nothing.
- Only while a request is being handled. Called outside one, it throws.
