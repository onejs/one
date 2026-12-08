const pending = new Map<string, Promise<void>>()
const ready = new Set<string>()
const loaded = new Set<string>()
// a prefetched route's sheets download and parse without applying, so the navigation
// that needs them applies them in its event instead of waiting for a load
const parked = new Map<string, HTMLLinkElement>()

export function loadClientStyles(
  paths: readonly string[] | undefined,
  initial: readonly string[] | undefined,
  park = false,
) {
  // styles already on the page need no wait, so a navigation to their route commits at once
  const missing = paths?.filter((path) => !initial?.includes(path) && !loaded.has(path))
  if (!missing?.length) return
  const waits: Promise<void>[] = []
  for (const path of missing) {
    const sheet = parked.get(path)
    if (park) {
      if (!sheet && !pending.has(path)) request(path, true)
      continue
    }
    if (sheet) {
      parked.delete(path)
      sheet.removeAttribute('media')
      if (ready.has(path)) {
        loaded.add(path)
        continue
      }
    }
    waits.push(pending.get(path) ?? request(path, false))
  }
  if (waits.length) return Promise.all(waits)
}

function request(path: string, park: boolean) {
  const style = document.createElement('link')
  style.rel = 'stylesheet'
  style.href = path
  if (park) {
    style.media = 'not all'
    parked.set(path, style)
  }
  const load = new Promise<void>((resolve, reject) => {
    style.onload = () => {
      ready.add(path)
      if (!parked.has(path)) loaded.add(path)
      resolve()
    }
    style.onerror = () => {
      pending.delete(path)
      parked.delete(path)
      style.remove()
      reject(new Error(`Unable to preload CSS for ${path}`))
    }
  })
  // a prefetch nobody awaits yet must not report its failure as unhandled
  load.catch(() => {})
  pending.set(path, load)
  document.head.append(style)
  return load
}
