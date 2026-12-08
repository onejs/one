import type { LoaderProps } from './webServerContract'

function deepEqual(left: unknown, right: unknown): boolean {
  if (Object.is(left, right)) return true
  if (
    typeof left !== 'object' ||
    typeof right !== 'object' ||
    left === null ||
    right === null
  ) {
    return false
  }
  if (left instanceof Date && right instanceof Date) {
    return Object.is(left.getTime(), right.getTime())
  }
  if (left instanceof RegExp && right instanceof RegExp) {
    return left.source === right.source && left.flags === right.flags
  }
  if (Array.isArray(left) || Array.isArray(right)) {
    if (!Array.isArray(left) || !Array.isArray(right) || left.length !== right.length) {
      return false
    }
    return left.every((item, index) => deepEqual(item, right[index]))
  }
  if (Object.getPrototypeOf(left) !== Object.getPrototypeOf(right)) return false
  const leftKeys = Object.keys(left)
  const rightKeys = Object.keys(right)
  if (leftKeys.length !== rightKeys.length) return false
  return leftKeys.every(
    (key) =>
      Object.hasOwn(right, key) &&
      deepEqual(Reflect.get(left, key), Reflect.get(right, key)),
  )
}

export function validateLoaderSearch(
  readSchemas: readonly (() => unknown)[],
  props: LoaderProps,
) {
  const query = new Map<string, string | string[]>()
  for (const [key, value] of new URLSearchParams(props.search)) {
    const previous = query.get(key)
    if (Array.isArray(previous)) previous.push(value)
    else query.set(key, previous === undefined ? value : [previous, value])
  }
  const search = Object.fromEntries(query)
  const merged = new Map<string, unknown>()
  for (const read of readSchemas) {
    const schema = read()
    const standard =
      (typeof schema === 'object' || typeof schema === 'function') &&
      schema &&
      '~standard' in schema
        ? schema['~standard']
        : undefined
    if (
      !standard ||
      typeof standard !== 'object' ||
      !('validate' in standard) ||
      typeof standard.validate !== 'function'
    ) {
      throw new Response('A loader search schema must implement Standard Schema', {
        status: 500,
      })
    }
    let result: unknown
    try {
      result = standard.validate(search)
    } catch (error) {
      throw new Response(
        error instanceof Error ? error.message : 'Invalid search schema',
        { status: 500 },
      )
    }
    if (
      result &&
      typeof result === 'object' &&
      'then' in result &&
      typeof result.then === 'function'
    ) {
      throw new Response('A loader search schema must validate synchronously', {
        status: 500,
      })
    }
    if (result && typeof result === 'object' && 'issues' in result && result.issues) {
      const issues = Array.isArray(result.issues) ? result.issues : []
      const messages = issues.flatMap((issue: unknown) =>
        issue &&
        typeof issue === 'object' &&
        'message' in issue &&
        typeof issue.message === 'string'
          ? [issue.message]
          : [],
      )
      throw new Response(
        messages.length
          ? `Invalid search params (${messages.join(', ')})`
          : 'Invalid search params',
        { status: 400 },
      )
    }
    const value =
      result && typeof result === 'object' && 'value' in result ? result.value : undefined
    if (!value || typeof value !== 'object' || Array.isArray(value)) {
      throw new Response('A loader search schema must produce an object', { status: 500 })
    }
    for (const [key, next] of Object.entries(value)) {
      if (merged.has(key) && !deepEqual(merged.get(key), next)) {
        throw new Response(`Search schemas produced different values for ${key}`, {
          status: 500,
        })
      }
      merged.set(key, next)
    }
  }
  return { ...props, searchParams: Object.fromEntries(merged) }
}
