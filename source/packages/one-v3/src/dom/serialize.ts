import type { DOMError, DOMValue } from './types'

export class DOMBridgeError extends Error {
  constructor(
    message: string,
    public code = 'DOM_PROTOCOL_ERROR',
  ) {
    super(message)
    this.name = 'DOMBridgeError'
  }
}

function invalid(path: string, reason: string): never {
  throw new DOMBridgeError(`${path}: ${reason}`, 'DOM_SERIALIZATION_ERROR')
}

export function serializeData(value: unknown, path = '$'): DOMValue {
  const ancestors = new Set<object>()
  function visit(item: unknown, at: string): DOMValue {
    if (item === null || typeof item === 'string' || typeof item === 'boolean')
      return item
    if (typeof item === 'number' && Number.isFinite(item)) return item
    if (typeof item !== 'object' || item === null)
      return invalid(at, `unsupported ${typeof item} value`)
    if (ancestors.has(item)) return invalid(at, 'cyclic value')
    if (!Array.isArray(item)) {
      const prototype = Object.getPrototypeOf(item)
      if (prototype !== Object.prototype && prototype !== null)
        return invalid(at, 'expected a plain object')
    }
    if (Object.getOwnPropertySymbols(item).length)
      return invalid(at, 'symbol properties are unsupported')
    ancestors.add(item)
    try {
      if (Array.isArray(item)) {
        return Array.from({ length: item.length }, (_, index) => {
          const descriptor = Object.getOwnPropertyDescriptor(item, String(index))
          const path = `${at}[${index}]`
          if (!descriptor || !('value' in descriptor))
            return invalid(path, 'array holes and accessors are unsupported')
          return visit(descriptor.value, path)
        })
      }
      const result: Record<string, DOMValue> = Object.create(null)
      for (const key of Object.keys(item).sort()) {
        const descriptor = Object.getOwnPropertyDescriptor(item, key)
        const path = `${at}[${JSON.stringify(key)}]`
        if (!descriptor || !('value' in descriptor))
          return invalid(path, 'accessor is unsupported')
        if (descriptor.value !== undefined) result[key] = visit(descriptor.value, path)
      }
      return result
    } finally {
      ancestors.delete(item)
    }
  }
  return visit(value, path)
}

export function serializeError(
  error: unknown,
  development = process.env.NODE_ENV !== 'production',
): DOMError {
  const fallback = { name: 'Error', message: 'An unsupported error was thrown' }
  try {
    if (error instanceof Error) {
      const result: DOMError = {
        name: String(error.name || 'Error'),
        message: String(error.message),
      }
      if ('code' in error && typeof error.code === 'string') result.code = error.code
      if (development && typeof error.stack === 'string') result.stack = error.stack
      return result
    }
    if (
      error === null ||
      ['string', 'number', 'boolean', 'undefined', 'bigint'].includes(typeof error)
    )
      return { name: 'Error', message: String(error) }
  } catch {
    return fallback
  }
  return fallback
}

export function deserializeError(error: DOMError) {
  const result = new DOMBridgeError(error.message, error.code || 'DOM_REMOTE_ERROR')
  result.name = error.name
  if (error.stack) result.stack = error.stack
  return result
}
