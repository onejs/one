import type { RouteModule, RouteSegment } from './manifest'

export type RouteParams = Record<string, string | string[]>

export interface RouteMatch<T extends RouteModule> {
  route: T
  params: RouteParams
}

type Value = string | string[]
type ParamEntry = [string, Value]
type PathPart = { encoded: string; decoded: string }

export function decodeRouteSegment(value: string) {
  if (!value.includes('%')) return value
  try {
    return decodeURIComponent(value)
  } catch {
    return value
  }
}

function captures(
  pattern: readonly RouteSegment[],
  path: readonly PathPart[],
  patternIndex: number,
  pathIndex: number,
  encodedParams: boolean,
): ParamEntry[] | undefined {
  if (patternIndex === pattern.length) return pathIndex === path.length ? [] : undefined
  const current = pattern[patternIndex]
  const part = path[pathIndex]
  const value = part?.decoded
  const nextPattern = patternIndex + 1

  switch (current.kind) {
    case 'group':
      return (
        (part?.encoded === `(${current.value})`
          ? captures(pattern, path, nextPattern, pathIndex + 1, encodedParams)
          : undefined) ?? captures(pattern, path, nextPattern, pathIndex, encodedParams)
      )
    case 'static':
      return current.value === value
        ? captures(pattern, path, nextPattern, pathIndex + 1, encodedParams)
        : undefined
    case 'notFound':
      return [['not-found', path.slice(pathIndex).map((part) => part.decoded)]]
    case 'param': {
      const matched =
        value &&
        value !== '+not-found' &&
        captures(pattern, path, nextPattern, pathIndex + 1, encodedParams)
      if (matched) {
        matched.push([current.name, encodedParams ? part.encoded : value])
        return matched
      }
      return current.optional
        ? captures(pattern, path, nextPattern, pathIndex, encodedParams)
        : undefined
    }
    case 'catchAll':
      for (let end = pathIndex + 1; end <= path.length; end++) {
        const matched = captures(pattern, path, nextPattern, end, encodedParams)
        if (matched) {
          matched.push([
            current.name,
            path
              .slice(pathIndex, end)
              .map((part) => (encodedParams ? part.encoded : part.decoded)),
          ])
          return matched
        }
      }
      return current.optional
        ? captures(pattern, path, nextPattern, pathIndex, encodedParams)
        : undefined
  }
}

export function matchRoute<T extends RouteModule>(
  routes: readonly T[],
  pathname: string,
  { encodedParams = false } = {},
): RouteMatch<T> | undefined {
  const path: PathPart[] = []
  let groups: string[] | undefined
  for (const encoded of pathname.split('/')) {
    if (!encoded) continue
    path.push({ encoded, decoded: decodeRouteSegment(encoded) })
    if (encoded[0] === '(' && /^\([^/()]+\)$/.test(encoded)) (groups ??= []).push(encoded)
  }
  for (const route of routes) {
    if (
      groups &&
      !groups.every((group) =>
        route.segments.some(
          (segment) => segment.kind === 'group' && `(${segment.value})` === group,
        ),
      )
    )
      continue
    const matched = captures(route.segments, path, 0, 0, encodedParams)
    if (matched) {
      if (matched.length > 1) matched.reverse()
      return { route, params: Object.fromEntries(matched) }
    }
  }
}
