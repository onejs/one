export type ItemEffect = (
  element: HTMLElement,
  signal: AbortSignal,
) => { finished: PromiseLike<unknown>; cancel(): void } | PromiseLike<unknown> | void

export function startItemEffect(
  effect: ItemEffect | undefined,
  element: HTMLElement,
  signal: AbortSignal,
) {
  const run = effect?.(element, signal)
  if (run && 'finished' in run) {
    const cancel = () => run.cancel()
    signal.addEventListener('abort', cancel, { once: true })
    return Promise.resolve(run.finished).finally(() =>
      signal.removeEventListener('abort', cancel),
    )
  }
  return Promise.resolve(run)
}
