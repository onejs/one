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
