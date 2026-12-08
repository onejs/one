import { readdirSync, readFileSync } from 'node:fs'
import { readFile } from 'node:fs/promises'
import { join } from 'node:path'
import { createElement, type ReactNode } from 'react'
import { watchFile } from 'one'
import { readMarkdownFrontmatter, renderMarkdown } from 'one/markdown'
import { refractor, type Root } from 'refractor'
import bash from 'refractor/lang/bash.js'
import c from 'refractor/lang/c.js'
import cpp from 'refractor/lang/cpp.js'
import css from 'refractor/lang/css.js'
import diff from 'refractor/lang/diff.js'
import javascript from 'refractor/lang/javascript.js'
import json from 'refractor/lang/json.js'
import jsx from 'refractor/lang/jsx.js'
import kotlin from 'refractor/lang/kotlin.js'
import markdown from 'refractor/lang/markdown.js'
import markup from 'refractor/lang/markup.js'
import objectivec from 'refractor/lang/objectivec.js'
import rust from 'refractor/lang/rust.js'
import sql from 'refractor/lang/sql.js'
import swift from 'refractor/lang/swift.js'
import toml from 'refractor/lang/toml.js'
import tsx from 'refractor/lang/tsx.js'
import typescript from 'refractor/lang/typescript.js'
import yaml from 'refractor/lang/yaml.js'
import { DocsCodeBlock } from './DocsCodeBlock'
import { createDocsMarkdownComponents } from './DocsMarkdown'
import type { PlatformBadge } from './sections'

for (const lang of [
  bash, c, cpp, css, diff, javascript, json, jsx, kotlin, markdown,
  markup, objectivec, rust, sql, swift, toml, tsx, typescript, yaml,
]) {
  refractor.register(lang)
}

const LANGUAGE_ALIASES: Record<string, string> = {
  sh: 'bash',
  shell: 'bash',
  zsh: 'bash',
  ts: 'typescript',
  js: 'javascript',
  html: 'markup',
  xml: 'markup',
  yml: 'yaml',
  objc: 'objectivec',
  'objective-c': 'objectivec',
  md: 'markdown',
  wgsl: 'rust',
  jsonc: 'json',
}

function renderRefractorNode(node: Root['children'][number], key: number): ReactNode {
  if (node.type === 'text') return node.value
  const classes = node.properties?.className
  return createElement(
    'span',
    { key, className: Array.isArray(classes) ? classes.join(' ') : undefined },
    ...node.children.map(renderRefractorNode),
  )
}

export function highlightSiteCode(source: string, language?: string): ReactNode {
  const normalized = language?.toLowerCase()
  const resolved = normalized ? (LANGUAGE_ALIASES[normalized] ?? normalized) : undefined
  if (resolved && refractor.registered(resolved)) {
    return refractor.highlight(source, resolved).children.map(renderRefractorNode)
  }
  return source
}

function createSiteRenderCode(codeTitles?: Map<string, string>) {
  return (source: string, language?: string): ReactNode => {
    const clean = source.replace(/\n$/, '')
    const fileName = codeTitles?.get(source) ?? codeTitles?.get(clean)
    return createElement(
      DocsCodeBlock,
      { code: clean, language, fileName },
      highlightSiteCode(clean, language),
    )
  }
}

export async function renderHighlightedSnippet(
  code: string,
  language: string,
  fileName?: string,
) {
  const info = fileName ? `${language} fileName=${fileName}` : language
  const md = `\`\`\`${info}\n${code.trim()}\n\`\`\``
  const codeTitles = extractCodeTitles(md)
  const components = createDocsMarkdownComponents(codeTitles)
  const { content } = await renderMarkdown(md, {
    components,
    renderCode: createSiteRenderCode(codeTitles),
  })
  return content
}

export type SiteFrontmatter = {
  title?: string
  description?: string
  subtitle?: string
  by?: string
  publishedAt?: string
  draft?: boolean
  hideTitle?: boolean
  platforms?: PlatformBadge[]
  slug: string
  readingTime?: { text: string; minutes: number; words: number }
  headings?: { id: string; title: string; priority: number }[]
  [key: string]: unknown
}

function asString(value: unknown): string | undefined {
  return typeof value === 'string' ? value : undefined
}

function estimateReadingTime(body: string) {
  const words = body.trim().split(/\s+/).filter(Boolean).length
  const minutes = Math.max(1, Math.round(words / 200))
  return { text: `${minutes} min read`, minutes, words }
}

// collect `fileName=...` or `title="..."` from fenced code blocks so DocsCodeBlock
// shows filename headers without changing One Markdown's parser
function extractCodeTitles(body: string): Map<string, string> {
  const titles = new Map<string, string>()
  const lines = body.replace(/\r\n?/g, '\n').split('\n')
  for (let i = 0; i < lines.length; i++) {
    const open = /^ {0,3}(`{3,}|~{3,})([^\n]*)$/.exec(lines[i])
    if (!open) continue
    const fence = open[1]
    const info = open[2]
    const nameMatch =
      /\b(?:fileName|title)=(?:"([^"]*)"|'([^']*)'|(\S+))/.exec(info) ??
      /^\s*[a-zA-Z0-9_-]+\s+([^\s`]+\.[a-zA-Z0-9]+)\s*$/.exec(info)
    const fileName = nameMatch ? (nameMatch[1] ?? nameMatch[2] ?? nameMatch[3]) : undefined
    const bodyLines: string[] = []
    for (i = i + 1; i < lines.length; i++) {
      const close = /^ {0,3}(`{3,}|~{3,})[ \t]*$/.exec(lines[i])
      if (close && close[1][0] === fence[0] && close[1].length >= fence.length) break
      bodyLines.push(lines[i])
    }
    if (fileName) {
      titles.set(bodyLines.join('\n'), fileName)
    }
  }
  return titles
}

function isPlatformBadge(value: string): value is PlatformBadge {
  return (
    value === 'iOS' || value === 'Android' || value === 'macOS' || value === 'Linux' || value === 'Web'
  )
}

function siteFrontmatter(
  frontmatter: Record<string, unknown>,
  body: string,
  slug: string,
): SiteFrontmatter {
  const platforms = asString(frontmatter.platforms)
    ?.split(',')
    .map((platform) => platform.trim())
    .filter(isPlatformBadge)
  return {
    ...frontmatter,
    title: asString(frontmatter.title),
    description: asString(frontmatter.description),
    subtitle: asString(frontmatter.subtitle),
    by: asString(frontmatter.by),
    publishedAt: asString(frontmatter.publishedAt),
    draft: frontmatter.draft === true || frontmatter.draft === 'true',
    hideTitle: frontmatter.hideTitle === true,
    platforms,
    slug,
    readingTime: estimateReadingTime(body),
  }
}

export function getAllSiteFrontmatter(directory: string): SiteFrontmatter[] {
  const files = readdirSync(directory).filter((name) => name.endsWith('.mdx'))
  return files.map((file) => {
    const slug = file.replace(/\.mdx$/, '')
    const source = readFileSync(join(directory, file), 'utf8')
    const { frontmatter, body } = readMarkdownFrontmatter(source)
    return siteFrontmatter(frontmatter, body, slug)
  })
}

export async function renderSiteMarkdown(directory: string, slug: string) {
  if (
    slug
      .split('/')
      .some((part) => !part || part === '.' || part === '..' || part.includes('\\'))
  ) {
    return null
  }
  const filePath = join(directory, `${slug}.mdx`)
  watchFile(filePath)
  let source: string
  try {
    source = await readFile(filePath, 'utf8')
  } catch (error) {
    if (error instanceof Error && 'code' in error && error.code === 'ENOENT') {
      return null
    }
    throw error
  }

  const { frontmatter, body } = readMarkdownFrontmatter(source)
  const codeTitles = extractCodeTitles(body)
  const components = createDocsMarkdownComponents(codeTitles)
  const { content, headings } = await renderMarkdown(body, {
    components,
    renderCode: createSiteRenderCode(codeTitles),
  })

  const mappedHeadings = headings.map(({ id, title, level }) => ({
    id,
    title,
    priority: level,
  }))

  return {
    content,
    rawMarkdown: `# ${asString(frontmatter.title) ?? slug}\n\n${asString(frontmatter.description) ? `${asString(frontmatter.description)}\n\n` : ''}${body.trim()}\n`,
    headings: mappedHeadings,
    frontmatter: { ...siteFrontmatter(frontmatter, body, slug), headings: mappedHeadings },
  }
}
