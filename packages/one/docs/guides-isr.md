---
title: "Incremental Static Regeneration"
description: "Cache SSR pages at the CDN edge with Cache-Control headers and stale-while-revalidate."
---

Incremental Static Regeneration (ISR) serves SSR pages from a CDN cache. The first request renders on the server and fills the cache, later visitors get the cached page, and an expired page is re-rendered in the background.

## Setting up ISR

Set `Cache-Control` with `setResponseHeaders` in an `+ssr.tsx` loader:

```tsx fileName=routes/blog/[slug]+ssr.tsx
import { setResponseHeaders, useLoader, type LoaderProps } from 'one'

export async function loader({ params }: LoaderProps<{ slug: string }>) {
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

## Cache header patterns

- **Standard ISR (1 hour fresh, 1 day stale)**: `public, s-maxage=3600, stale-while-revalidate=86400`
- **Long-lived content (1 day fresh, 1 week stale)**: `public, s-maxage=86400, stale-while-revalidate=604800`
- **Frequently changing content (5 minutes fresh, 1 hour stale)**: `public, s-maxage=300, stale-while-revalidate=3600`
- **User-specific or real-time pages**: `private, no-store`

## Conditional caching

Cache the public page, and skip the cache for signed-in users:

```tsx fileName=routes/dashboard+ssr.tsx
import { setResponseHeaders, type LoaderProps } from 'one'

export async function loader({ request }: LoaderProps) {
  const cookies = request?.headers.get('cookie') ?? ''
  const isAuthenticated = cookies.includes('session=')

  if (isAuthenticated) {
    await setResponseHeaders((headers) => {
      headers.set('Cache-Control', 'private, no-store')
    })
    return { user: await getUser(cookies) }
  }

  await setResponseHeaders((headers) => {
    headers.set('Cache-Control', 'public, s-maxage=3600, stale-while-revalidate=86400')
  })
  return { user: null }
}
```

## Caching API routes

In an `+api.ts` endpoint, set `Cache-Control` on the `Response`:

```ts fileName=routes/api/posts+api.ts
export async function GET() {
  const posts = await fetchPosts()

  return Response.json(posts, {
    headers: {
      'Cache-Control': 'public, s-maxage=300, stale-while-revalidate=3600',
    },
  })
}
```

## CDN support

Vercel, Cloudflare, CloudFront and Fastly honor `s-maxage` and `stale-while-revalidate` when their cache rules allow HTML to be cached. On Cloudflare Workers, add a Cache Rule for the cacheable routes, or use the Workers Cache API for finer control.

## Choosing between SSG, ISR, and SSR

| Strategy | Route file | Best for | Trade-off |
| --- | --- | --- | --- |
| **SSG** | `+ssg.tsx` | Docs, marketing pages, content known at build time | No server work; a change needs a rebuild |
| **ISR** | `+ssr.tsx` + `Cache-Control` | Large blogs, catalogs, public profiles | Fast after the first request; stale for at most the window you set |
| **SSR** | `+ssr.tsx` + `private, no-store` | Dashboards, per-user or live views | Always fresh; renders on every request |

## Related

- [Render modes](render-modes.md)
- [Loaders](routing-loader.md)
- [Skew protection](guides-skew-protection.md)
- [Deployment](guides-deployment.md)
