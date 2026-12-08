export const skewRecoveryQuery = '__one_skew='

// this function also runs in the inline document bootstrap, so it has no captures
export function recoverSkew(query: string, destination?: string) {
  if (typeof window === 'undefined') return false
  const key = '__one_skew_reload'
  const now = Date.now()
  try {
    const last = window.sessionStorage.getItem(key)
    if (last && now - Number(last) <= 10_000) return false
    window.sessionStorage.setItem(key, String(now))
  } catch {
    return false
  }
  const { location } = window
  let url: URL
  try {
    url = new URL(destination ?? location.href, location.href)
  } catch {
    return false
  }
  if (url.protocol !== 'http:' && url.protocol !== 'https:') return false
  if (url.origin === location.origin) {
    url.search +=
      (url.search ? '&' : '?') + query + now + '-' + Math.random().toString(36).slice(2)
  }
  if (destination) location.assign(url)
  else location.replace(url)
  return true
}
