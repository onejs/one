import { encodeReservedFilenameChars } from '@one/route-manifest/loaders'
import { earlyLinkTaps } from '../../one-v3/src/router/earlyLinkTaps'
import { controlSelectionCss } from '../../one-v3/src/style/controlSelection'
import { routeBuildKey } from './webServerContract'
import type { WebClientAssets } from './types'
import type { WebServerBuild } from './webServerContract'
import type { PageRoute } from '@one/route-manifest'

export const spaDocumentPath = '/__one/spa.html'

// an spa page whose +ssg layouts a static export renders
export function hasStaticShell({ mode, layouts }: PageRoute) {
  return mode === 'spa' && layouts.some(({ mode }) => mode === 'ssg')
}

export function hasOnePath({ segments }: PageRoute) {
  return !segments.some((segment) => 'optional' in segment || segment.kind === 'notFound')
}

type DocumentAssets = Pick<WebServerBuild['routeToBuildInfo'][string], 'preloads' | 'css'>

function escapeAttribute(value: string) {
  return value.replaceAll('&', '&amp;').replaceAll('"', '&quot;')
}

export function mapSpaDocuments(
  info: WebServerBuild,
  documents?: Map<string, DocumentAssets | undefined>,
  staticExport = false,
) {
  let found = false
  for (const route of info.manifest.pages) {
    if (
      route.slot ||
      route.intercept ||
      route.mode !== 'spa' ||
      (staticExport
        ? hasStaticShell(route) && hasOnePath(route)
        : route.layouts.some(({ mode }) => mode === 'ssg' || mode === 'ssr'))
    ) {
      continue
    }
    const notFound = route.segments.at(-1)?.kind === 'notFound'
    const cleanPath = info.routeToBuildInfo[routeBuildKey(route)].cleanPath
    const routePath = notFound ? cleanPath.replace(/\[([^\]]+)\]/g, ':$1') : cleanPath
    if (Object.hasOwn(info.routeMap, routePath)) continue
    if (
      !documents ||
      notFound ||
      route.segments.some((segment) => 'optional' in segment)
    ) {
      documents?.set(spaDocumentPath, undefined)
      info.routeMap[routePath] = spaDocumentPath
    } else {
      const path = encodeReservedFilenameChars(
        routePath.endsWith('/') ? `${routePath}index.html` : `${routePath}.html`,
      )
      if (documents.has(path)) throw new Error(`duplicate SPA document: ${path}`)
      documents.set(path, info.routeToBuildInfo[routeBuildKey(route)])
      info.routeMap[routePath] = path
    }
    found = true
  }
  return found
}

export function renderSpaDocument(
  client: WebClientAssets,
  route?: DocumentAssets,
  skewProtection = false,
  cacheKey?: string,
) {
  const css = route?.css ?? client.css ?? []
  const styles = css
    .map((path) => {
      const contents = client.cssContentsByPath?.[path]
      return contents
        ? `<style>${contents.replace(/<(?=\/style)/gi, '<\\')}</style>`
        : `<link rel="stylesheet" href="${escapeAttribute(path)}">`
    })
    .join('')
  const safeJson = (value: object) => JSON.stringify(value).replaceAll('<', '\\u003c')
  const header =
    '<script>globalThis.global=globalThis;' +
    'globalThis.__one_server_context__=' +
    safeJson({ mode: 'spa', css, cacheKey }) +
    ';globalThis.__oneLoadedCSS=new Set(' +
    safeJson(css) +
    ')</script>'
  const entry = escapeAttribute(client.entry)
  const preload = new Set([
    ...(client.bootstrapPreloads?.common ?? []),
    ...(client.bootstrapPreloads?.spa ?? []),
    ...(route?.preloads ?? [client.entry, ...(client.entryPreloads ?? [])]),
  ])
  const dependencies = new Set<string>()
  for (const path of preload) {
    for (const dependency of client.staticPreloads?.get(path) ?? [])
      if (!preload.has(dependency)) dependencies.add(dependency)
  }
  const links = (paths: Set<string>) =>
    [...paths]
      .map((path) => `<link rel="modulepreload" href="${escapeAttribute(path)}">`)
      .join('')
  const controlStyle = `<style>@layer {${controlSelectionCss}}</style>`
  return `<!doctype html><html><head><script>${earlyLinkTaps(skewProtection)}</script>${controlStyle}${links(preload)}${header}${styles}${links(dependencies)}<script type="module" src="${entry}"></script></head><body></body></html>`
}
