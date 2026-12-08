// pure mappings for the ios fonts backend: uri scheme classes, the cache
// file extension default, and the benign registration outcomes, matching
// the nitro swift they replace.
type FontScheme = 'file' | 'remote' | 'unsupported'

export function classifyScheme(scheme: string | null | undefined): FontScheme {
  const normalized = (scheme ?? '').toLowerCase()
  if (normalized === 'file') return 'file'
  if (normalized === 'http' || normalized === 'https') return 'remote'
  return 'unsupported'
}

export function fontExtension(pathExtension: string | null | undefined): string {
  return pathExtension ? pathExtension : 'ttf'
}

export function dataUriFontExtension(header: string): string {
  const lower = header.toLowerCase()
  if (lower.includes('otf') || lower.includes('opentype')) return 'otf'
  if (lower.includes('woff2')) return 'woff2'
  if (lower.includes('woff')) return 'woff'
  return 'ttf'
}

// a registration the loader proceeds past: the font was already usable,
// possibly under a different name than requested.
export function isBenignRegisterError(kind: string | null | undefined): boolean {
  return kind === 'alreadyRegistered' || kind === 'duplicatedName'
}
