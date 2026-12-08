---
title: "Loaders"
description: "Load server data, cache headers, and redirects for web and native routes with automatic client tree-shaking."
---

Export a `loader` from a page or `_layout.tsx` to load data on the server before the route renders.

| Route type | When the loader runs |
| --- | --- |
| `+ssg` routes | Runs at build time and its data ships with the page. |
| `+ssr` routes | Runs on the server for every request. |
| Native routes | TypeScript routes on iOS, macOS, Android, and Linux fetch SSR loader results from `ONE_SERVER_URL` and read SSG loader data from the bundle. |

One strips `loader` exports and their server-only imports from client and native bundles. The return value is sent to the client, so never return secrets.

## Reading loader data

### useLoader

```tsx fileName=routes/notes/[id]+ssr.tsx
import { useLoader, type LoaderProps } from 'one'

export async function loader({ params }: LoaderProps<{ id: string }>) {
  return { title: `Note ${params.id}` }
}

export default function NotePage() {
  const { title } = useLoader(loader)
  return <h1>{title}</h1>
}
```

### useLoaderState

Use `useLoaderState(loader)` when you need the loading state or a refetch:

```tsx
import { useLoaderState } from 'one'

export async function loader() {
  return { count: 42 }
}

export default function StatsPage() {
  const { data, refetch, state } = useLoaderState(loader)

  return (
    <section>
      <p>Count: {data.count}</p>
      <button type="button" onClick={refetch} disabled={state === 'loading'}>
        Refresh
      </button>
    </section>
  )
}
```

### refetchLoader and onClientLoaderResolve

| Helper | Behavior |
| --- | --- |
| `await refetchLoader('/notes/42')` | Re-runs a path's loader from outside React and updates the components that read it. |
| `onClientLoaderResolve(({ loaderData, loaderProps }) => ...)` | Called at the top level of the root layout; sees hydrated loader data before the first render. |
| `useMatches()`, `useMatch(routeId)`, `usePageMatch()` | Read loader data across the active layouts and page. |

## Loader arguments

| Property | Availability | Description |
| --- | --- | --- |
| `params` | SSG, SSR, SPA | Dynamic segment values from brackets such as `[id]` or `[...rest]`. |
| `path` | SSG, SSR, SPA | The pathname, for example `"/notes/42"`. |
| `search` | SSG, SSR, SPA | The query string, for example `"?sort=price"`. Empty at build time. |
| `subdomain` | SSR | The host name without its last two labels (`"app"` for `app.example.com`); absent for an IP address. |
| `request` | SSR only | The Web `Request`. Read cookies with `request.headers.get('Cookie')`. |
| `searchParams` | SSR only | The output of the route's `useSearchParams(schema)` schemas, typed through `RouteType<'/path'>['LoaderProps']`. An invalid query answers `400` before the loader runs. See [useSearchParams](hooks-useSearchParams.md#validated-search-params-in-loaders). |

## Redirects and thrown responses

Throw or return `redirect()` from an SSR loader to guard a route before any data reaches the client:

```tsx fileName=routes/dashboard+ssr.tsx
import { redirect, useLoader, type LoaderProps } from 'one'

export async function loader({ request }: LoaderProps) {
  const cookie = request?.headers.get('cookie') ?? ''
  if (!cookie.includes('session=')) {
    throw redirect('/login')
  }
  return { signedIn: true }
}

export default function Dashboard() {
  const { signedIn } = useLoader(loader)
  return <main>{signedIn ? 'Welcome back' : null}</main>
}
```

A direct page load gets an HTTP 302. A client-side navigation gets the redirect instead of the loader data and replaces the history entry. See [Loader redirects](guides-loader-redirects.md).

Throw any `Response`, such as `throw new Response('Not found', { status: 404 })`, to answer with it instead of rendering.

## Response headers and caching

Call `setResponseHeaders` in a loader to set CDN cache rules (ISR), `Set-Cookie` or other headers:

```tsx
import { setResponseHeaders, type LoaderProps } from 'one'

export async function loader({ params }: LoaderProps<{ slug: string }>) {
  await setResponseHeaders((headers) => {
    headers.set('Cache-Control', 'public, s-maxage=3600, stale-while-revalidate=86400')
  })
  return { slug: params.slug }
}
```

### loaderCache

Export `loaderCache` to share one loader run between concurrent SSR requests, and optionally keep the result in memory for a short time:

```tsx
export const loaderCache = (params: { id: string }, request?: Request) => ({
  key: `${params.id}:${request?.headers.get('x-user-id') ?? 'anon'}`,
  ttl: 100, // milliseconds
})
```

Return a plain string key to share only in-flight runs, with no caching afterwards.

## File-watching HMR

Call `watchFile(filePath)` in a loader that reads a file from disk (Markdown, JSON, YAML). During `one dev`, saving that file re-runs the loader without a full reload. In production and on the client it does nothing. The example needs [Node declarations for the server import](environment.md#server-module-types).

```ts
import { watchFile } from 'one'
import { readFile } from 'node:fs/promises'

export async function loader({ params }: { params: { slug: string } }) {
  const path = `./content/${params.slug}.md`
  watchFile(path)
  return { raw: await readFile(path, 'utf8') }
}
```

## Route validation

Validate params, or check something asynchronously, before a navigation completes:

| API | Behavior |
| --- | --- |
| `export const validateParams = zodParamValidator(z.object({ id: z.string().uuid() }))` | Throws `ParamValidationError` on mismatch. |
| `export async function validateRoute({ params, search, pathname, href })` | Returns `{ valid: true }` or `{ valid: false, error, details? }`. |
| `useValidationState()` | Returns `{ status, error, lastValidatedHref }` where `status` is `'idle' \| 'validating' \| 'error' \| 'valid'`. |

## Server Components

Loaders can also return JSX rendered on the server, with `'use client'` islands for interactive parts. See [Server Components](server-components.md).
