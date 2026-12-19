export const RuntimeKind = { ReactNative: 1, UI: 2, Worker: 3 } as const

type Kind = (typeof RuntimeKind)[keyof typeof RuntimeKind]

// nested worklets can call back into react on the same js runtime.
export function invokeRuntime<A extends unknown[], R>(
  kind: Kind,
  fn: (...args: A) => R,
  args: A,
): R {
  const previous = globalThis.__RUNTIME_KIND
  if (kind === previous) return fn(...args)
  const worklet = globalThis._WORKLET
  globalThis.__RUNTIME_KIND = kind
  globalThis._WORKLET = kind !== RuntimeKind.ReactNative
  try {
    return fn(...args)
  } finally {
    globalThis._WORKLET = worklet
    globalThis.__RUNTIME_KIND = previous
  }
}

export function runOnUISync<A extends unknown[], R>(
  fn: (...args: A) => R,
  ...args: A
): R {
  return invokeRuntime(RuntimeKind.UI, fn, args)
}
