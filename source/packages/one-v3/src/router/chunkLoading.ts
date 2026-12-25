import { lazy, type ComponentType } from 'react'
import { recoverSkew, skewRecoveryQuery } from './skewRecovery'

const chunkFailure =
  /Failed to fetch dynamically imported module|error loading dynamically imported module|Importing a module script failed|Unable to preload CSS for/

export function isChunkLoadError(error: unknown): boolean {
  return chunkFailure.test(error instanceof Error ? error.message : String(error))
}

// a failed chunk load happens before the url changes, so recovery loads the
// destination (when known) rather than reloading the page being left
export function handleSkewError(destination?: string): boolean {
  return recoverSkew(skewRecoveryQuery, destination)
}

// browsers report a chunk a deploy replaced and a lost connection in the same words
async function serverAnswers() {
  if (typeof window === 'undefined' || !window.location?.protocol.startsWith('http'))
    return true
  try {
    await fetch(window.location.href, {
      method: 'HEAD',
      cache: 'no-store',
      redirect: 'manual',
      signal: AbortSignal.timeout(5000),
    })
    return true
  } catch {
    return false
  }
}

export async function loadWithRetry<T>(
  load: () => Promise<T>,
  {
    attempts = 3,
    delayMs = 500,
    delay = (ms) => new Promise<void>((resolve) => setTimeout(resolve, ms)),
    onChunkErrorExhausted = handleSkewError,
  }: {
    attempts?: number
    delayMs?: number
    delay?: (ms: number) => Promise<void>
    onChunkErrorExhausted?: () => boolean
  } = {},
): Promise<T> {
  for (let remaining = attempts; ; remaining--) {
    try {
      return await load()
    } catch (error) {
      if (remaining > 0) {
        await delay(delayMs)
        continue
      }
      if (isChunkLoadError(error) && (await serverAnswers()) && onChunkErrorExhausted())
        return new Promise<never>(() => {})
      throw error
    }
  }
}

export function lazyWithRetry<T extends ComponentType<any>>(
  load: () => Promise<{ default: T }>,
  options?: Parameters<typeof loadWithRetry>[1],
) {
  return lazy(() => loadWithRetry(load, options))
}
