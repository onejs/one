import { platformSuffixes } from './routePlatform'
import type { RenderMode, RoutePlatform } from './routePlatform'

const extension =
  /\.(?:(web|ios|android|macos|linux|windows|desktop|native)\.)?([jt]sx?|swift|kt)$/
const renderSuffix = /\+(api|spa|ssg|ssr)$/
const group = /^\(([^/()]+)\)$/

export interface ManifestOptions {
  platform?: RoutePlatform
  defaultMode?: RenderMode
  native?: boolean
}

export interface RouteEntry {
  kind: 'page' | 'api' | 'layout' | 'middleware' | 'document' | 'sitemap'
  parts: string[]
  file: string
  scope: string
  parents: readonly string[]
  mode?: RenderMode
}

export function fileStem(file: string) {
  const suffix = extension.exec(file)
  if (suffix) return file.slice(0, suffix.index).replace(/^\.\//, '')
}

export function fileRenderMode(part: string) {
  const mode = renderSuffix.exec(part)?.[1]
  if (mode === 'api' || mode === 'spa' || mode === 'ssg' || mode === 'ssr') return mode
}

export function selectRouteFiles(
  files: readonly string[],
  { platform, native }: ManifestOptions,
) {
  const selected = new Map<string, { file: string; priority: number }>()
  const suffixes = platform ? platformSuffixes(platform) : []
  for (const file of [...files].sort()) {
    if (/\.d\.(?:\w+\.)?[jt]s$|\.(?:test|server|loader)\.[jt]sx?$/.test(file)) continue
    const suffix = extension.exec(file)
    if (!suffix) continue
    const [, variant, language] = suffix
    if (
      (language === 'swift' &&
        (!native || (platform && platform !== 'ios' && platform !== 'macos'))) ||
      (language === 'kt' && (!native || (platform && platform !== 'android')))
    )
      continue
    const index = variant ? suffixes.indexOf(variant) : -1
    const nativeLanguage = language === 'swift' || language === 'kt'
    const priority = !variant
      ? nativeLanguage && platform
        ? suffixes.length + 2
        : 1
      : index < 0
        ? 0
        : suffixes.length - index + 1
    if (!priority) continue
    const path = file.slice(0, suffix.index).replace(/^\.\//, '')
    const previous = selected.get(path)
    if (previous?.priority === priority)
      throw new Error(`Multiple route files at ${path}: ${previous.file}, ${file}`)
    if (!previous || previous.priority < priority) selected.set(path, { file, priority })
  }
  return selected
}

export function fileRouteEntries(
  files: readonly string[],
  options: ManifestOptions,
  {
    flat = false,
    prefix = [],
    scope = '',
    parents = [],
  }: {
    flat?: boolean
    prefix?: readonly string[]
    scope?: string
    parents?: readonly string[]
  } = {},
): RouteEntry[] {
  const entries: RouteEntry[] = []
  for (const [path, { file }] of selectRouteFiles(files, options)) {
    const parts = path.split('/')
    if (flat)
      parts[parts.length - 1] = parts[parts.length - 1].replace(/\.page(?=\+|$)/, '')
    const filename = parts[parts.length - 1]
    const leaf = filename.replace(renderSuffix, '')
    const directory = parts.slice(0, -1)
    const renderMode =
      fileRenderMode(filename) ?? directory.map(fileRenderMode).findLast(Boolean)
    const mode = renderMode === 'api' ? undefined : renderMode
    let kind: RouteEntry['kind']
    if (!directory.length && (leaf === '_commands' || leaf === '_desktop')) continue
    if (leaf === '_layout') kind = 'layout'
    else if (leaf === '_middleware') kind = 'middleware'
    else if (leaf === '+html' && !directory.length && !prefix.length) kind = 'document'
    else if (leaf === '+sitemap' && !directory.length && !prefix.length) kind = 'sitemap'
    else if (leaf === '+not-found' || !leaf.startsWith('+'))
      kind = renderMode === 'api' ? 'api' : 'page'
    else continue

    let variants: string[][] = [[]]
    for (const part of parts) {
      const names = group
        .exec(part)?.[1]
        .split(',')
        .map((name) => name.trim())
        .filter(Boolean)
      const alternatives = names?.length ? names.map((name) => `(${name})`) : [part]
      variants = variants.flatMap((parts) => alternatives.map((name) => [...parts, name]))
    }
    for (const variant of variants) {
      const parentScopes = [scope]
      const directoryParts = variant.slice(0, -1)
      for (const part of directoryParts)
        parentScopes.push(parentScopes.at(-1) + '/' + part)
      const routeParts = [
        ...prefix,
        ...directoryParts.map((part) => part.replace(renderSuffix, '')),
      ]
      if ((kind === 'page' || kind === 'api') && leaf !== 'index' && leaf !== '_default')
        routeParts.push((variant.at(-1) ?? leaf).replace(renderSuffix, ''))
      entries.push({
        kind,
        parts: routeParts,
        file,
        mode,
        scope: parentScopes.at(-1) ?? scope,
        parents: [...parents, ...parentScopes],
      })
    }
  }
  return entries
}
