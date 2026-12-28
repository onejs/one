import * as React from 'react'

let shared: Record<'H' | 'T' | 'S', unknown> | undefined

export const clientInternals =
  '__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE'
export function getInternals() {
  if (shared) return shared
  const value: unknown = Reflect.get(React, clientInternals)
  if (
    typeof value !== 'object' ||
    value === null ||
    !('H' in value) ||
    !('T' in value) ||
    !('S' in value)
  )
    throw new Error('One React runtime requires React 19.3 client internals')
  return (shared = value)
}
export const ElementType = Symbol.for('react.transitional.element')
export const PortalType = Symbol.for('react.portal')
export const FragmentType = Symbol.for('react.fragment')
export const StrictModeType = Symbol.for('react.strict_mode')
export const ProfilerType = Symbol.for('react.profiler')
export const SuspenseType = Symbol.for('react.suspense')
export const ActivityType = Symbol.for('react.activity')
export const ContextType = Symbol.for('react.context')
export const ConsumerType = Symbol.for('react.consumer')
export const ForwardRefType = Symbol.for('react.forward_ref')
export const LazyType = Symbol.for('react.lazy')
export const MemoType = Symbol.for('react.memo')

export function reactType(value: unknown): unknown {
  return typeof value === 'object' && value !== null && '$$typeof' in value
    ? value.$$typeof
    : null
}

export function readGetter(receiver: object, name: PropertyKey): unknown {
  return Reflect.get(receiver, name)
}

export function isThenable(value: unknown): value is PromiseLike<unknown> {
  return (
    ((typeof value === 'object' && value !== null) || typeof value === 'function') &&
    'then' in value &&
    typeof value.then === 'function'
  )
}

type ThenableResult = {
  status: 'pending' | 'fulfilled' | 'rejected'
  value: unknown
}

const thenables = new WeakMap<PromiseLike<unknown>, ThenableResult>()

export function readThenable(value: PromiseLike<unknown>): unknown {
  if ('status' in value) {
    if (value.status === 'fulfilled' && 'value' in value) return value.value
    if (value.status === 'rejected' && 'reason' in value) throw value.reason
  }
  let result = thenables.get(value)
  if (!result) {
    const tracked: ThenableResult = { status: 'pending', value: undefined }
    thenables.set(value, tracked)
    value.then(
      (resolved) => {
        tracked.status = 'fulfilled'
        tracked.value = resolved
      },
      (reason) => {
        tracked.status = 'rejected'
        tracked.value = reason
      },
    )
    result = tracked
  }
  if (result.status === 'fulfilled') return result.value
  if (result.status === 'rejected') throw result.value
  throw value
}
