import {
  renderMarkdownBlock,
  renderMarkdownContent,
  type MarkdownComponents,
  type MarkdownHeading,
  type MarkdownOptions,
} from '../platform/markdownBlockCore'

export { renderMarkdownBlock }
export type { MarkdownComponents, MarkdownHeading, MarkdownOptions }

function parseBrowserFrontmatter(raw: string): Record<string, unknown> {
  const out: Record<string, unknown> = {}
  const lines = raw.split(/\r?\n/)
  let activeArrayKey: string | null = null
  for (const line of lines) {
    const trimmed = line.trim()
    if (!trimmed || trimmed.startsWith('#')) continue
    if (activeArrayKey && /^-\s+/.test(trimmed)) {
      const existing = out[activeArrayKey]
      const list = Array.isArray(existing) ? existing : []
      list.push(parseScalar(trimmed.replace(/^-\s+/, '')))
      out[activeArrayKey] = list
      continue
    }
    const colon = line.indexOf(':')
    if (colon <= 0) {
      activeArrayKey = null
      continue
    }
    const key = line.slice(0, colon).trim()
    const rest = line.slice(colon + 1).trim()
    if (!rest) {
      out[key] = []
      activeArrayKey = key
      continue
    }
    activeArrayKey = null
    out[key] = parseScalar(rest)
  }
  return out
}

function parseScalar(raw: string): unknown {
  if (
    (raw.startsWith('"') && raw.endsWith('"')) ||
    (raw.startsWith("'") && raw.endsWith("'"))
  ) {
    return raw.slice(1, -1)
  }
  if (raw === 'true') return true
  if (raw === 'false') return false
  if (raw === 'null' || raw === '~') return null
  if (/^-?\d+(?:\.\d+)?$/.test(raw)) return Number(raw)
  return raw
}

export function readMarkdownFrontmatter(source: string) {
  const front = /^\uFEFF?---[ \t]*\r?\n([\s\S]*?)^---[ \t]*(?:\r?\n|$)/m.exec(source)
  if (front?.index !== 0) return { frontmatter: {}, body: source }
  if (typeof Bun === 'undefined' || !Bun.YAML?.parse) {
    return {
      frontmatter: parseBrowserFrontmatter(front[1]),
      body: source.slice(front[0].length),
    }
  }
  const value: unknown = Bun.YAML.parse(front[1])
  if (
    value !== null &&
    value !== undefined &&
    (typeof value !== 'object' || Array.isArray(value))
  ) {
    throw new Error('[one] Markdown frontmatter must be a YAML mapping')
  }
  const frontmatter: Record<string, unknown> = Object.fromEntries(
    Object.entries(value ?? {}),
  )
  return { frontmatter, body: source.slice(front[0].length) }
}

export async function renderMarkdown(source: string, options: MarkdownOptions = {}) {
  const { frontmatter, body } = readMarkdownFrontmatter(source)
  return { frontmatter, ...(await renderMarkdownContent(body, options)) }
}
