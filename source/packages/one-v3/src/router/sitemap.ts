import type { OneRouter } from './routeTypes'
import type { RouteManifest, RouteModule } from '@one/route-manifest'

export interface SitemapType {
  contextKey: string
  filename: string
  href: string | OneRouter.Href
  isInitial: boolean
  isInternal: boolean
  isGenerated: boolean
  children: SitemapType[]
}

export function getSitemap(manifest: RouteManifest): SitemapType {
  const layouts = new Map<string, SitemapType>()
  function item(route: RouteModule, filename: string): SitemapType {
    return {
      contextKey: route.file,
      filename,
      href: route.pattern,
      isInitial: false,
      isInternal: false,
      isGenerated: false,
      children: [],
    }
  }
  const rootLayout = manifest.layouts.find((layout) => layout.pattern === '/')
  const root: SitemapType = rootLayout
    ? item(rootLayout, '_layout')
    : {
        contextKey: './_layout',
        filename: '_layout',
        href: '/',
        isInitial: false,
        isInternal: true,
        isGenerated: true,
        children: [],
      }
  layouts.set('/', root)
  const orderedLayouts = [...manifest.layouts].sort(
    (a, b) => a.segments.length - b.segments.length,
  )
  for (const layout of orderedLayouts) {
    if (layout === rootLayout) continue
    const filename = layout.file
      .replace(/\.(?:[a-z]+\.)?[jt]sx?$/, '')
      .split('/')
      .slice(-2)
      .join('/')
    const entry = item(layout, filename)
    let parent = layout.pattern
    let owner: SitemapType | undefined
    while (parent !== '/') {
      parent = parent.slice(0, parent.lastIndexOf('/')) || '/'
      owner = layouts.get(parent)
      if (owner) break
    }
    const parentEntry = owner ?? root
    parentEntry.children.push(entry)
    layouts.set(layout.pattern, entry)
  }
  for (const page of manifest.pages) {
    const layout = page.layouts.at(-1)
    const directory = layout?.file.slice(0, layout.file.lastIndexOf('/') + 1) ?? './'
    const filename = page.file
      .slice(directory.length)
      .replace(/\.(?:[a-z]+\.)?[jt]sx?$/, '')
    const parent = layouts.get(layout?.pattern ?? '/') ?? root
    parent.children.push(item(page, filename))
  }
  return root
}
