// deno-lint-ignore-file
/* eslint-disable */
// biome-ignore: needed import
import type { OneRouter } from 'one'

declare module 'one' {
  export namespace OneRouter {
    export interface __routes<T extends string = string> extends Record<string, unknown> {
      StaticRoutes: `/`
      DynamicRoutes: `/play/${OneRouter.SingleRoutePart<T>}`
      DynamicRouteTemplate: `/play/[level]`
      IsTyped: true
      RouteTypes: {
        "/play/[level]": RouteInfo<{ "level": string }, "/play/[level]">
      }
    }
  }
}

type RouteInfo<Params extends object, Path extends string> = {
  Params: Params
  LoaderProps: import('one').LoaderProps<Params, OneRouter.LoaderSearchParams<Path>>
}