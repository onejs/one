export interface OneLinkingConfig {
  scheme?: string | string[]
  prefixes?: string[]
  exclude?: string[]
  filter?(url: string): boolean
}

function withLeadingSlash(path: string) {
  return '/' + path.replace(/^\/+/, '')
}

export function nativeRouteHref(url: string, config: OneLinkingConfig = {}) {
  if (config.filter && !config.filter(url)) return
  const href = linkedHref(url, config)
  if (href && !config.exclude?.includes(href.split(/[?#]/, 1)[0])) return href
}

function linkedHref(url: string, config: OneLinkingConfig) {
  const schemes = [config.scheme ?? []]
    .flat()
    .filter(Boolean)
    .map((scheme) => scheme.replace(/:\/+$/, '') + '://')
  const prefixes = [...(config.prefixes ?? []).filter(Boolean), ...schemes].sort(
    (a, b) => b.length - a.length,
  )
  for (const prefix of prefixes) {
    if (!url.startsWith(prefix)) continue
    const path = url.slice(prefix.length)
    if (!prefix.endsWith('/') && path && !/^[/?#]/.test(path)) continue
    return withLeadingSlash(path)
  }
  const shortScheme = /^[^/:?#]+:(?!\/\/)/.exec(url)?.[0]
  if (
    shortScheme &&
    !/^https?:$/i.test(shortScheme) &&
    (!prefixes.length ||
      prefixes.some(
        (prefix) =>
          prefix === shortScheme ||
          prefix === shortScheme + '//' ||
          prefix === shortScheme + '///',
      ))
  )
    return withLeadingSlash(url.slice(shortScheme.length))
  if (prefixes.length) return
  if (url.startsWith('/')) return withLeadingSlash(url)
  const scheme = /^[^/:?#]+:\/\//.exec(url)?.[0]
  if (!scheme) return
  const afterScheme = url.slice(scheme.length)
  if (!/^https?:/i.test(scheme)) return withLeadingSlash(afterScheme)
  const host = /^[^/?#]+/.exec(afterScheme)?.[0]
  if (host) return withLeadingSlash(afterScheme.slice(host.length))
}
