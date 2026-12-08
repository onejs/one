---
title: "Routing exports"
description: "Reference for every special export supported in One route and layout files."
---

A route file default-exports a React component. Optional named exports control data loading, static generation, error recovery, Suspense, validation, restoration, hydration timing and sitemap entries.

<Notice>
  `_layout.tsx` files only support `default`, `loader`, `ErrorBoundary`, `SuspenseFallback`, `restore`, and `hydrate`.
</Notice>

## loader

Loads route data on the server at build time (`+ssg`) or per request (`+ssr`). Its server imports are removed from client and native bundles. See [Loaders](routing-loader.md).

## loaderCache

Shares one loader run between concurrent SSR requests, and can keep the result for `ttl` milliseconds:

```ts fileName=routes/items/[id]+ssr.tsx
export const loaderCache = (params: { id: string }) => ({
  key: params.id,
  ttl: 100,
})
```

## generateStaticParams

Required for a dynamic `+ssg` route such as `[slug]+ssg.tsx`. Returns the params for each page to render at build time. It is removed from client bundles.

```ts fileName=routes/blog/[year]/[slug]+ssg.tsx
export async function generateStaticParams() {
  return [
    { year: '2026', slug: 'one' },
  ]
}
```

## ErrorBoundary

Catches render errors and loader failures in the route or layout below it:

```tsx fileName=routes/dashboard+ssr.tsx
import type { ErrorBoundaryProps } from 'one'

export function ErrorBoundary({ error, retry }: ErrorBoundaryProps) {
  return (
    <section style={{ padding: 24 }}>
      <h2>Something went wrong</h2>
      <p>{error.message}</p>
      <button type="button" onClick={() => retry()}>
        Try again
      </button>
    </section>
  )
}

export default function Dashboard() {
  return <main>Dashboard</main>
}
```

`ErrorBoundaryProps` has `error`, `retry()` and an optional `route` (`pathname`, `routeName`, `params`, `errorType`, `componentStack`).

## SuspenseFallback

Export from a `_layout.tsx` to render a fallback while a child route suspends, for example on a suspense query or a lazy component. Nested layouts use the nearest one.

Each route that mounts on the client is its own Suspense boundary: a pushed stack screen, a tab on its first visit, or the next route in a `<Slot />`. While a route suspends, its place shows the fallback, or nothing if no layout exports one. The layouts around it, their headers and tab bars stay, as with a native push. Routes in the first render, including server-rendered ones, have no boundary of their own and suspend into the nearest boundary above them.

```tsx fileName=routes/(app)/_layout.tsx
import { Slot, type SuspenseFallbackProps } from 'one'
import * as UI from 'one/ui'

export function SuspenseFallback({ params }: SuspenseFallbackProps) {
  return (
    <div style={{ display: 'flex', gap: 8, alignItems: 'center', padding: 16 }}>
      <UI.Spinner />
      <span>Loading {params.id ?? 'page'}...</span>
    </div>
  )
}

export default function AppLayout() {
  return <Slot />
}
```

## restore

With `router.restore` on, an app reopens the route it was on. Export `restore = false` to keep a transient route from reopening after relaunch, or a function that returns `false`, `null` or a path to open instead:

```ts fileName=routes/checkout.tsx
import type { RouteRestore } from 'one'

export const restore: RouteRestore = false
```

```ts fileName=routes/notes/[id].tsx
import type { RouteRestore } from 'one'

export const restore: RouteRestore = ({ pathname }) => {
  return pathname.startsWith('/notes/') ? pathname : '/'
}
```

## hydrate

Export `hydrate` from a route or `_layout.tsx` to override [`web.hydrate`](configuration.md#hydration). One uses the route export first, then the nearest layout that exports `hydrate`, then the project setting. Add this to `routes/docs/_layout.tsx` to use `'intent'` for its pages.

```tsx fileName=routes/docs/_layout.tsx
export const hydrate = 'intent'
```

## validateParams and validateRoute

Validate params, or check something asynchronously, before a navigation completes. The example uses Zod; install it with `bun add zod`.

```ts
import { zodParamValidator } from 'one'
import { z } from 'zod'

export const validateParams = zodParamValidator(
  z.object({ id: z.string().uuid() }),
)
```

For async checks, export `validateRoute({ params, search, pathname, href })` returning `{ valid: true }` or `{ valid: false, error, details? }`.

## sitemap

Sets the route's entry in the generated `sitemap.xml` when `web.sitemap` is on in `one.config.ts`:

```ts fileName=routes/blog/[slug]+ssg.tsx
export const sitemap = {
  priority: 0.8,
  changefreq: 'daily' as const,
  lastmod: '2026-11-22',
}
```

Set `export const sitemap = { exclude: true }` to omit a route from the sitemap.
