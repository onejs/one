---
title: "useParams"
description: "Read dynamic route segment parameters and query values for the currently mounted route."
---

`useParams()` returns the parameters of the screen it is called in: dynamic path segments (`[id]`, `[...slug]`) and decoded query values, with path segments winning when a name is in both. To validate the query or update it with types, use [`useSearchParams`](hooks-useSearchParams.md).

It stays bound to its own screen: a screen under a pushed one, or in a hidden tab, keeps its own parameters. To follow the active route from anywhere, use [`useActiveParams`](hooks-useActiveParams.md).

## Basic usage

```tsx fileName=routes/posts/[id].tsx
import { useParams } from 'one'

// URL: /posts/123?sort=date
export default function PostPage() {
  const { id, sort } = useParams()
  return (
    <p>
      Post {id}, sorted by {sort}
    </p>
  )
}
```

## Typed parameters with createRoute

`createRoute` types the parameters from `routes.d.ts`:

```tsx fileName=routes/posts/[id].tsx
import { createRoute } from 'one'

const route = createRoute<'/posts/[id]'>()

export default function PostPage() {
  const { id } = route.useParams()
  return <h1>Post {id}</h1>
}
```

To have One add a typed helper to each dynamic route file, set `typedRoutesGeneration` in `one.config.ts` (`'runtime'` adds `const route = createRoute<...>()`, `'type'` adds `type Route = RouteType<...>`):

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  router: {
    experimental: {
      typedRoutesGeneration: 'runtime',
    },
  },
} satisfies OneProjectOptions
```

You can also write the type yourself, `useParams<{ id: string; sort?: 'date' | 'title' }>()`; nothing checks it at runtime. A catch-all route (`[...slug].tsx`) returns `slug` as a `string[]`.

## useParams vs useActiveParams vs useRouteValues

| Hook | Scope | Best for |
| --- | --- | --- |
| `useParams` | Mounted screen | Page components and screen-level UI |
| `useActiveParams` | Globally active route | Layouts, breadcrumbs, and analytics |
| [`useRouteValues`](hooks-useRouteValues.md) | Globally active route (`one/values`) | Sidebars, lists, and tab bars with zero container re-renders |

`useLocalSearchParams` is the same hook under another name.
