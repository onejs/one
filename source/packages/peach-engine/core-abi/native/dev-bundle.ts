export function startDevBundle(
  bundleURL: string,
  dispose: () => void,
  error: (message: string, reload?: () => void) => void,
) {
  const fetchBundle = globalThis.fetch
  let disconnect: (() => void) | undefined
  let loading = false

  async function load() {
    if (loading) return
    loading = true
    try {
      const response = await fetchBundle(bundleURL).catch(() => undefined)
      if (!response) {
        error(
          `Can't reach one dev at ${new URL(bundleURL).host}. Start one dev, then reload.`,
        )
        return
      }
      const code = await response.text()
      if (!response.ok)
        throw new Error(code || `Bundle request failed (${response.status})`)
      disconnect?.()
      disconnect = undefined
      dispose()
      ;(0, eval)(code)
    } catch (cause) {
      error(
        cause instanceof Error ? cause.stack || cause.message : String(cause),
        disconnect ? undefined : load,
      )
    } finally {
      loading = false
    }
  }
  globalThis.__oneNativeHost = {
    bundleURL,
    reload: () => void load(),
    error,
    onConnect: (close) => {
      disconnect = close
    },
  }
  void load()
  return () => disconnect?.()
}
