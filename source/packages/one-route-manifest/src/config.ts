import type { RenderMode } from './routePlatform'

export interface RouteOptions {
  mode?: RenderMode
}

export type RouteConfig = readonly RouteDefinition[]

export type RouteDefinition =
  | {
      kind: 'index' | 'layout'
      file: string
      options?: RouteOptions
      children?: RouteConfig
    }
  | {
      kind: 'route'
      path: string
      file: string
      options?: RouteOptions
      children?: RouteConfig
    }
  | { kind: 'group'; name: string; children: RouteConfig }
  | { kind: 'api'; path: string; file: string }
  | { kind: 'middleware' | 'document' | 'notFound'; file: string }
  | { kind: 'dir'; prefix: string; directory: string }

export function index(file: string, options?: RouteOptions): RouteDefinition {
  return { kind: 'index', file, options }
}

export function route(path: string, file: string, children?: RouteConfig): RouteDefinition
export function route(
  path: string,
  file: string,
  options?: RouteOptions,
  children?: RouteConfig,
): RouteDefinition
export function route(
  path: string,
  file: string,
  childrenOrOptions?: RouteConfig | RouteOptions,
  children?: RouteConfig,
): RouteDefinition {
  if (isRouteList(childrenOrOptions))
    return { kind: 'route', path, file, children: childrenOrOptions }
  return { kind: 'route', path, file, options: childrenOrOptions, children }
}

export function layout(
  file: string,
  children: RouteConfig,
  options?: RouteOptions,
): RouteDefinition {
  return { kind: 'layout', file, children, options }
}

export function group(name: string, children: RouteConfig): RouteDefinition {
  return { kind: 'group', name, children }
}

export function api(path: string, file: string): RouteDefinition {
  return { kind: 'api', path, file }
}

export function middleware(file: string): RouteDefinition {
  return { kind: 'middleware', file }
}

export function document(file: string): RouteDefinition {
  return { kind: 'document', file }
}

export function notFound(file: string): RouteDefinition {
  return { kind: 'notFound', file }
}

export function dir(prefixOrDirectory: string, directory?: string): RouteDefinition {
  return {
    kind: 'dir',
    prefix: directory ? prefixOrDirectory : '',
    directory: directory ?? prefixOrDirectory,
  }
}

function isRouteList(
  value: RouteConfig | RouteOptions | undefined,
): value is RouteConfig {
  return Array.isArray(value)
}
