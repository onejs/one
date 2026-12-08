import { matchesGlob } from 'node:path'

type ChangeFrequency =
  | 'always'
  | 'hourly'
  | 'daily'
  | 'weekly'
  | 'monthly'
  | 'yearly'
  | 'never'

export interface SitemapOptions {
  baseUrl?: string
  exclude?: string[]
  priority?: number
  changefreq?: ChangeFrequency
}

export type SitemapRoute = {
  path: string
  routeExport?: {
    exclude?: boolean
    priority?: number
    changefreq?: ChangeFrequency
    lastmod?: Date | string
  }
}

function escapeXml(value: string) {
  return value
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&apos;')
}

export function generateSitemap(routes: SitemapRoute[], options: SitemapOptions) {
  const envUrl = process.env.ONE_SERVER_URL
  const baseUrl = (
    options.baseUrl ??
    (envUrl === 'undefined' ? '' : envUrl) ??
    ''
  ).replace(/\/$/, '')
  const entries: string[] = []
  for (const { path, routeExport } of routes) {
    if (
      routeExport?.exclude ||
      options.exclude?.some((pattern) => matchesGlob(path, pattern))
    )
      continue
    const { lastmod } = routeExport ?? {}
    const date = lastmod instanceof Date ? lastmod.toISOString().slice(0, 10) : lastmod
    const changefreq = routeExport?.changefreq ?? options.changefreq
    const priority = (routeExport?.priority ?? options.priority ?? 0.5).toFixed(1)
    entries.push(
      [
        '  <url>',
        `    <loc>${escapeXml(baseUrl + path)}</loc>`,
        ...(date ? [`    <lastmod>${escapeXml(date)}</lastmod>`] : []),
        ...(changefreq ? [`    <changefreq>${escapeXml(changefreq)}</changefreq>`] : []),
        `    <priority>${priority}</priority>`,
        '  </url>',
      ].join('\n'),
    )
  }
  return [
    '<?xml version="1.0" encoding="UTF-8"?>',
    '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">',
    ...entries,
    '</urlset>',
    '',
  ].join('\n')
}
