import type { RouteType } from './routeTypes'
import type { Endpoint, Middleware } from '@one/bundler/web-server'

export type { Middleware }
export type WorkerContext = NonNullable<Parameters<Endpoint>[1]['worker']>
export type MiddlewareContext = Parameters<Middleware>[0]['context']
export type WorkerEnv = NonNullable<WorkerContext['env']>
export type WorkerExecutionContext = NonNullable<WorkerContext['executionCtx']>
export type APIRouteContext<Params = Record<string, string>> = Parameters<
  Endpoint<Params>
>[1]
export type APIRouteHandler<Params = Record<string, string>> = Endpoint<
  Params,
  Response | Promise<Response>
>

export function createMiddleware(middleware: Middleware) {
  return middleware
}

export function createAPIRoute<Path extends string = string>(
  handler: APIRouteHandler<RouteType<Path>['Params']>,
) {
  return handler
}
