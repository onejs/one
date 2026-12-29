// the one owner for the pattern: independent per-item work whose count makes
// a serial loop the dominant cost, or whose fan-out would outrun a connection
// limit. a failed worker stops new claims; rejection waits for already-started
// items to finish.
export async function mapLimit<T, R>(
  items: readonly T[],
  limit: number,
  worker: (item: T, index: number) => Promise<R>,
): Promise<R[]> {
  const results = new Array<R>(items.length)
  let next = 0
  let failure: { error: unknown } | undefined
  await Promise.all(
    Array.from({ length: Math.min(limit, items.length) }, async () => {
      while (!failure && next < items.length) {
        const index = next++
        try {
          results[index] = await worker(items[index]!, index)
        } catch (error) {
          failure ??= { error }
        }
      }
    }),
  )
  if (failure) throw failure.error
  return results
}

export function createLimiter(slots: number) {
  let active = 0
  const highWaiting: (() => void)[] = []
  const waiting: (() => void)[] = []
  return async <T>(
    task: () => Promise<T>,
    priority: 'high' | 'normal' = 'normal',
  ): Promise<T> => {
    // a released slot passes straight to the next waiter, so active never exceeds slots.
    if (active < slots) active++
    else {
      // cross-request-promise: each queue belongs to one build, replay or cli operation
      await new Promise<void>((resolve) =>
        (priority === 'high' ? highWaiting : waiting).push(resolve),
      )
    }
    try {
      return await task()
    } finally {
      const next = highWaiting.shift() ?? waiting.shift()
      if (next) next()
      else active--
    }
  }
}
