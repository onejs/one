---
title: useLoader
---

`useLoader(loader)` returns the loader data of the route it is rendered in: the page's data in a page and its components, the layout's data in a layout. Passing `loader` gives the result its type; the data comes from the route, so pass the loader exported by that route's file.

## Usage

```tsx
import { useLoader } from 'one'

export function loader() {
  return { hello: 'world' }
}

export default function Page() {
  const data = useLoader(loader)

  return (
    <>{data.hello}</>
  )
}
```

If the loader threw, `useLoader` throws the error so the nearest error boundary shows it.

## When data loads

One loads a route's data before it shows the route, once per URL path. Navigating to `/user/2` from `/user/1` loads `/user/2`'s data; going back to `/user/1` reuses the data it already has. An [`ssr`](render-modes.md#ssr) route also keys its data by query, so `/search?q=world` loads again after `/search?q=hello`; other routes ignore the query.

To load again, call `refetch` from [useLoaderState](hooks-useLoaderState.md) or [`refetchLoader`](hooks-useLoaderState.md#refetchloader).

## TypeScript

The result has the type the loader returns, after awaiting:

```tsx
export function loader() {
  return {
    user: { id: 1, name: 'John' },
    posts: [] as Post[]
  }
}

export default function Page() {
  const data = useLoader(loader)
  // data.user.name is string
  // data.posts is Post[]
}
```

## Related

- [useLoaderState](hooks-useLoaderState.md): loader data with `refetch` and a loading state
- [useMatches](hooks-useMatches.md): loader data of every matched route
- [Loaders](routing-loader.md): writing route loaders
- [Layout loaders](routing-layouts.md#layout-loaders)
