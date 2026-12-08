const basePath = process.env.ONE_BASE_PATH ?? ''

export function withBasePath(href: string) {
  return href.startsWith('/') && !href.startsWith('//') ? basePath + href : href
}

export function withoutBasePath(href: string) {
  if (!basePath || !href.startsWith(basePath)) return href
  const rest = href.slice(basePath.length)
  if (rest.startsWith('/')) return rest
  return !rest || rest.startsWith('?') || rest.startsWith('#') ? '/' + rest : href
}
