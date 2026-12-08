---
title: "Typed routes"
description: "Automatic TypeScript route definitions in routes.d.ts for Link, useRouter, createRoute, createAPIRoute, and href."
---

`one dev` and `one check` read your routes and write `routes.d.ts`, so every `<Link href>`, `useRouter().push()`, `createRoute()`, `createAPIRoute()` and `href()` call is checked against the routes and params that exist.

## Generated types

`routes.d.ts` augments the `OneRouter.__routes` interface in `one`:

```ts
import type { OneRouter } from 'one'

declare module 'one' {
  export namespace OneRouter {
    export interface __routes<T extends string = string> extends Record<string, unknown> {
      StaticRoutes: '/' | '/about' | '/docs'
      DynamicRoutes: `/docs/${OneRouter.SingleRoutePart<T>}`
      DynamicRouteTemplate: '/docs/[slug]'
      IsTyped: true
      RouteTypes: {
        '/docs/[slug]': RouteInfo<{ slug: string }>
      }
    }
  }
}

type RouteInfo<Params = Record<string, never>> = {
  Params: Params
  LoaderProps: {
    path: string
    search?: string
    subdomain?: string
    params: Params
    request?: Request
  }
}
```

Do not edit `routes.d.ts`; `one dev` and `one check` rewrite it when routes change.

## Using createRoute

`createRoute<'/docs/[slug]'>()` returns a `createLoader` and a `useParams` typed for that route:

```tsx fileName=routes/docs/[slug]+ssg.tsx
import { createRoute, useLoader } from 'one'

const route = createRoute<'/docs/[slug]'>()

export const loader = route.createLoader(async ({ params }) => {
  // params.slug is typed as string
  return { slug: params.slug }
})

export default function DocPage() {
  const params = route.useParams()
  const { slug } = useLoader(loader)
  return <h1>{slug ?? params.slug}</h1>
}
```

Catch-all segments such as `[...path]` type `params.path` as `string[]`.

## Using RouteType

For types without a runtime helper, use `RouteType`:

```tsx fileName=routes/docs/[slug]+ssg.tsx
import type { RouteType } from 'one'

type DocRoute = RouteType<'/docs/[slug]'>

export async function loader({ params }: DocRoute['LoaderProps']) {
  return { slug: params.slug }
}
```

## Auto-inserting route helpers

Set `router.experimental.typedRoutesGeneration` to have One add `createRoute` (`'runtime'`) or `RouteType` (`'type'`) to each new route file:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  router: {
    experimental: {
      typedRoutesGeneration: 'runtime', // false | 'type' | 'runtime'
    },
  },
} satisfies OneProjectOptions
```

## Typed API routes and href

- `createAPIRoute<'/api/users/[id]'>` in a `+api.ts` file types `params`.
- `href('/docs/[slug]', { slug: 'quick-start' })` builds a typed path.
