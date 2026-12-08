// deno-lint-ignore-file
/* eslint-disable */
// biome-ignore: needed import
import type { OneRouter } from 'one'

declare module 'one' {
  export namespace OneRouter {
    export interface __routes<T extends string = string> extends Record<string, unknown> {
      StaticRoutes:
        | `/(content)/apis`
        | `/(content)/blog`
        | `/(content)/docs`
        | `/(content)/examples`
        | `/(content)/ios-reference`
        | `/(content)/native`
        | `/(content)/plans`
        | `/(content)/ui`
        | `/(content)`
        | `/`
        | `/apis`
        | `/blog`
        | `/docs`
        | `/examples`
        | `/ios-reference`
        | `/native`
        | `/plans`
        | `/ui`
      DynamicRoutes:
        | `/(content)/blog/${OneRouter.SingleRoutePart<T>}`
        | `/(content)/docs/${OneRouter.SingleRoutePart<T>}`
        | `/(content)/ios-reference/${OneRouter.SingleRoutePart<T>}/${OneRouter.SingleRoutePart<T>}`
        | `/(content)/ios-reference/${OneRouter.SingleRoutePart<T>}`
        | `/(content)/native/${OneRouter.SingleRoutePart<T>}`
        | `/(content)/plans/${OneRouter.SingleRoutePart<T>}`
        | `/blog/${OneRouter.SingleRoutePart<T>}`
        | `/docs/${OneRouter.SingleRoutePart<T>}`
        | `/ios-reference/${OneRouter.SingleRoutePart<T>}/${OneRouter.SingleRoutePart<T>}`
        | `/ios-reference/${OneRouter.SingleRoutePart<T>}`
        | `/native/${OneRouter.SingleRoutePart<T>}`
        | `/plans/${OneRouter.SingleRoutePart<T>}`
      DynamicRouteTemplate:
        | `/(content)/blog/[slug]`
        | `/(content)/docs/[slug]`
        | `/(content)/ios-reference/[framework]/[type]`
        | `/(content)/ios-reference/[framework]`
        | `/(content)/native/[slug]`
        | `/(content)/plans/[slug]`
        | `/blog/[slug]`
        | `/docs/[slug]`
        | `/ios-reference/[framework]/[type]`
        | `/ios-reference/[framework]`
        | `/native/[slug]`
        | `/plans/[slug]`
      IsTyped: true
      RouteTypes: {
        "/(content)/blog/[slug]": RouteInfo<{ "slug": string }, "/(content)/blog/[slug]">
        "/(content)/docs/[slug]": RouteInfo<{ "slug": string }, "/(content)/docs/[slug]">
        "/(content)/ios-reference/[framework]": RouteInfo<{ "framework": string }, "/(content)/ios-reference/[framework]">
        "/(content)/ios-reference/[framework]/[type]": RouteInfo<{ "framework": string; "type": string }, "/(content)/ios-reference/[framework]/[type]">
        "/(content)/native/[slug]": RouteInfo<{ "slug": string }, "/(content)/native/[slug]">
        "/(content)/plans/[slug]": RouteInfo<{ "slug": string }, "/(content)/plans/[slug]">
        "/blog/[slug]": RouteInfo<{ "slug": string }, "/blog/[slug]">
        "/docs/[slug]": RouteInfo<{ "slug": string }, "/docs/[slug]">
        "/ios-reference/[framework]": RouteInfo<{ "framework": string }, "/ios-reference/[framework]">
        "/ios-reference/[framework]/[type]": RouteInfo<{ "framework": string; "type": string }, "/ios-reference/[framework]/[type]">
        "/native/[slug]": RouteInfo<{ "slug": string }, "/native/[slug]">
        "/plans/[slug]": RouteInfo<{ "slug": string }, "/plans/[slug]">
      }
    }
  }
}

type RouteInfo<Params, Path extends string> = {
  Params: Params
  LoaderProps: import('one').LoaderProps<Params, OneRouter.LoaderSearchParams<Path>>
}