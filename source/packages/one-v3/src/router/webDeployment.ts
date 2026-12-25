import { connectBrowserHistory, type RunNavigation } from './browserHistory'
import { handleSkewError, loadWithRetry } from './chunkLoading'
import { withBasePath } from './webBasePath'
import type { LoaderStore } from './loaderStore'
import type { NavigationSession } from './navigationSession'

export function webDeployment(cacheKey: string, mode: string | undefined) {
  let stale = false
  let destination: string | undefined
  // a prefetch only guesses at the next page, so its failure never navigates
  function load<T>(read: () => T, prefetch = () => false): Promise<Awaited<T>> {
    return loadWithRetry(() => Promise.resolve(read()), {
      onChunkErrorExhausted: () =>
        !prefetch() && mode !== 'false' && handleSkewError(destination),
    })
  }

  function prepare(href: string) {
    destination = withBasePath(href)
  }

  function connect(session: NavigationSession, run: RunNavigation, loaders: LoaderStore) {
    const disconnect = connectBrowserHistory(session, run, loaders, () => stale)
    if (mode !== 'proactive') return disconnect
    const controller = new AbortController()
    const timer = window.setInterval(async () => {
      const response = await fetch(withBasePath('/version.json'), {
        cache: 'no-cache',
        signal: controller.signal,
      }).catch(() => undefined)
      if (!response?.ok) return
      const data: unknown = await response.json().catch(() => undefined)
      if (
        !data ||
        typeof data !== 'object' ||
        !('version' in data) ||
        typeof data.version !== 'string' ||
        data.version === cacheKey
      )
        return
      stale = true
      window.clearInterval(timer)
      window.dispatchEvent(
        new CustomEvent('one-version-update', { detail: { version: data.version } }),
      )
    }, 120_000)
    return () => {
      controller.abort()
      window.clearInterval(timer)
      disconnect()
    }
  }
  return { connect, load, prepare }
}
