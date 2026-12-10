import type { PageRoute, RouteManifest, RouteModule, RouteSegment } from './manifest'

function routeVariants(pattern: string) {
  let variants = ['']
  for (const part of pattern.split('/').filter(Boolean)) {
    variants = variants.flatMap((prefix) =>
      part.startsWith('(') && part.endsWith(')')
        ? [prefix, `${prefix}/${part}`]
        : [`${prefix}/${part}`],
    )
  }
  return variants.map((path) => path || '/')
}

function template(path: string) {
  return (
    '\x60' +
    path.replaceAll('\\', '\\\\').replaceAll('\x60', '\\x60').replaceAll('${', '\\${') +
    '\x60'
  )
}

function union(values: Set<string>) {
  const sorted = [...values].sort()
  return sorted.length < 2
    ? ` ${sorted[0] ?? 'never'}`
    : '\n        | ' + sorted.join('\n        | ')
}

function dynamicParts(path: string, segments: readonly RouteSegment[]) {
  const placeholders = new Map<string, string>()
  const properties: string[] = []
  for (const segment of segments) {
    if (segment.kind !== 'param' && segment.kind !== 'catchAll') continue
    const name = segment.kind === 'catchAll' ? `...${segment.name}` : segment.name
    const key = segment.optional ? `[[${name}]]` : `[${name}]`
    placeholders.set(
      key,
      segment.kind === 'catchAll' ? '${string}' : '${OneRouter.SingleRoutePart<T>}',
    )
    const type = segment.kind === 'catchAll' ? 'string[]' : 'string'
    properties.push(
      `${JSON.stringify(segment.name)}${segment.optional ? '?' : ''}: ${type}`,
    )
  }

  const parts = path.split('/').slice(1)
  let patterns = ['']
  for (const part of parts) {
    const value = placeholders.get(part) ?? template(part).slice(1, -1)
    patterns = patterns.flatMap((prefix) =>
      part.startsWith('[[') && placeholders.has(part)
        ? [prefix, `${prefix}/${value}`]
        : [`${prefix}/${value}`],
    )
  }
  return {
    patterns: patterns.map((pattern) => '\x60' + (pattern || '/') + '\x60'),
    properties,
  }
}

export function routeDeclarations(
  manifest: Pick<RouteManifest, 'pages' | 'layouts'>,
  getSearchTypes?: (file: string, layouts: readonly string[]) => readonly string[],
) {
  const concrete = new Set<string>()
  const dynamic = new Set<string>()
  const typed = new Map<string, string>()
  const schemas = new Map<string, readonly string[]>()

  const routes: (PageRoute | RouteModule)[] = [...manifest.pages, ...manifest.layouts]
  for (const route of routes) {
    if ('slot' in route && route.slot) continue
    if (route.segments.some((segment) => segment.kind === 'notFound')) continue
    const types =
      'layouts' in route &&
      getSearchTypes?.(
        route.file,
        route.layouts.map((layout) => layout.file),
      )
    for (const path of routeVariants(route.pattern)) {
      if (types && types.length && !schemas.has(path)) schemas.set(path, types)
      const { patterns, properties } = dynamicParts(path, route.segments)
      if (properties.length) {
        for (const pattern of patterns) dynamic.add(pattern)
        typed.set(path, `{ ${properties.join('; ')} }`)
      } else {
        concrete.add(template(path))
      }
    }
  }
  const schemaFields = (type: 'SearchParamsOf' | 'SearchOutputOf') =>
    [...schemas]
      .sort(([a], [b]) => a.localeCompare(b))
      .map(
        ([path, types]) =>
          `        ${JSON.stringify(path)}: ${types.map((schema) => `OneRouter.${type}<${schema}>`).join(' & ')}`,
      )
      .join('\n')
  const routeTypes = [...typed]
    .sort(([a], [b]) => a.localeCompare(b))
    .map(
      ([path, params]) =>
        `        ${JSON.stringify(path)}: RouteInfo<${params}, ${JSON.stringify(path)}>`,
    )
    .join('\n')
  return `// deno-lint-ignore-file
/* eslint-disable */
// biome-ignore: needed import
import type { OneRouter } from 'one'

declare module 'one' {
  export namespace OneRouter {
    export interface __routes<T extends string = string> extends Record<string, unknown> {
      StaticRoutes:${union(concrete)}
      DynamicRoutes:${union(dynamic)}
      DynamicRouteTemplate:${union(new Set([...typed.keys()].map(template)))}
      IsTyped: true${
        schemas.size
          ? `
      SearchParamTypes: {
${schemaFields('SearchParamsOf')}
      }
      SearchParamOutputs: {
${schemaFields('SearchOutputOf')}
      }`
          : ''
      }${
        typed.size
          ? `
      RouteTypes: {
${routeTypes}
      }`
          : ''
      }
    }
  }
}${
    typed.size
      ? `

type RouteInfo<Params extends object, Path extends string> = {
  Params: Params
  LoaderProps: import('one').LoaderProps<Params, OneRouter.LoaderSearchParams<Path>>
}`
      : ''
  }`
}
export function appMetaDeclaration(configImport: string): string {
  return `
type OneConfigAppMeta<T> = T extends { app: { meta: infer Meta extends object } }
  ? Meta
  : {}

declare module 'one' {
  interface AppMeta extends OneConfigAppMeta<typeof import(${JSON.stringify(configImport)})['default']> {}
}
`
}
