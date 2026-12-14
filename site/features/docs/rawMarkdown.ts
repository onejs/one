import { SITE_CONFIG } from '~/features/siteConfig'

const docsSources = bySlug(
  import.meta.glob<string>('../../data/docs/*.mdx', {
    query: '?raw',
    import: 'default',
    eager: true,
  }),
)

const nativeSources = bySlug(
  import.meta.glob<string>('../../data/native/*.mdx', {
    query: '?raw',
    import: 'default',
    eager: true,
  }),
)

function bySlug(sources: Record<string, string>) {
  return new Map(
    Object.entries(sources).map(([path, source]) => [
      path.split('/').pop()!.replace(/\.mdx$/, ''),
      source,
    ]),
  )
}

function stripFrontmatter(raw: string): { title?: string; description?: string; body: string } {
  if (!raw.startsWith('---\n')) return { body: raw.trim() }
  const end = raw.indexOf('\n---\n', 4)
  if (end < 0) return { body: raw.trim() }
  const header = raw.slice(4, end)
  const title = /^title:\s*(.+)$/m.exec(header)?.[1]?.trim().replace(/^["']|["']$/g, '')
  const description = /^description:\s*(.+)$/m
    .exec(header)?.[1]
    ?.trim()
    .replace(/^["']|["']$/g, '')
  return { title, description, body: raw.slice(end + 5).trim() }
}

function cleanMdxToMarkdown(body: string, origin: string): string {
  let out = body
  // convert custom doc layout components into readable plain Markdown
  out = out.replace(/<\/?(?:Layers|TopicGroup)[^>]*>/g, (tag) => {
    const title = /title="([^"]+)"/.exec(tag)?.[1]
    return title ? `\n### ${title}\n` : ''
  })
  out = out.replace(
    /<Layer\s+title="([^"]+)"[^>]*>([\s\S]*?)<\/Layer>/g,
    (_m, title: string, inner: string) => `- **${title}**: ${inner.trim()}`,
  )
  out = out.replace(
    /<Topic\s+href="([^"]+)"\s+title="([^"]+)"[^>]*>([\s\S]*?)<\/Topic>/g,
    (_m, href: string, title: string, inner: string) =>
      `- [${title}](${toMarkdownUrl(href, origin)}): ${inner.trim()}`,
  )
  out = out.replace(
    /<Notice[^>]*>([\s\S]*?)<\/Notice>/g,
    (_m, inner: string) => `> ${inner.trim().replace(/\n+/g, '\n> ')}`,
  )
  out = out.replace(/<DenseBenchmarkShowcase[^>]*\/>/g, '')
  out = out.replace(/<DocExamples[^>]*\/>/g, '')
  // rewrite internal /docs/... and /native/... links to raw .md endpoints
  out = out.replace(
    /\]\((\/(?:docs|native)(?:\/[a-z0-9-]+)?)(#[^)]+)?\)/gi,
    (_m, path: string, hash = '') => `](${toMarkdownUrl(path, origin)}${hash})`,
  )
  // keep default-origin URLs in docs aligned with whichever host serves the request
  if (origin !== SITE_CONFIG.defaultOrigin) {
    out = out.replaceAll(SITE_CONFIG.defaultOrigin, origin)
  }
  return out.replace(/\n{3,}/g, '\n\n').trim()
}

function toMarkdownUrl(route: string, origin: string): string {
  const clean = route.replace(/\/$/, '')
  if (clean === '/native') return `${origin}/native/overview.md`
  if (clean.startsWith('/docs/') || clean.startsWith('/native/')) {
    return clean.endsWith('.md') ? `${origin}${clean}` : `${origin}${clean}.md`
  }
  return clean.startsWith('/') ? `${origin}${clean}` : clean
}

export function renderDocMarkdown(
  section: 'docs' | 'native',
  slug: string,
  origin: string,
): string | null {
  const map = section === 'docs' ? docsSources : nativeSources
  const raw = map.get(slug)
  if (!raw) return null
  const { title, description, body } = stripFrontmatter(raw)
  const header = [
    title ? `# ${title}` : null,
    description ? `\n> ${description}` : null,
  ]
    .filter(Boolean)
    .join('\n')
  const cleaned = cleanMdxToMarkdown(body, origin)
  return `${header ? `${header}\n\n` : ''}${cleaned}\n`
}

export function renderSkillMarkdown(origin: string): string {
  const raw = docsSources.get('introduction') ?? ''
  const { body } = stripFrontmatter(raw)
  const overview = cleanMdxToMarkdown(body, origin)
    .replace(/^!\[[^\]]*\]\(\/[^)]+\)\s*$/gm, '')
    .replace(/\n{3,}/g, '\n\n')
    .trim()
  return `---
name: one
description: Build web, iOS, macOS, Android, and Linux apps with One from one React, HTML, and CSS codebase.
---

# One

> Append \`.md\` to any One doc page URL to fetch it as raw Markdown (for example \`${origin}/docs/app-model.md\` or \`${origin}/native/camera.md\`).

${overview}

## Agent workflow

- Install the standalone binary globally: \`curl -fsSL ${origin}/install.sh | sh\` (macOS Apple Silicon and Linux x64/arm64; update anytime with \`one upgrade\`).
- Start a project: \`one create my-app && cd my-app && one dev\` (or drop a single \`index.tsx\` in an empty directory and run \`one dev\`).
- Native builds: \`one build --target ios-simulator\`, \`one build --target macos\`, \`one build --target android\`, and \`one build --target linux\`.
- Point your editor or coding agent at \`one mcp\` over stdio, or read bundled local docs in \`.one/docs/README.md\`.
- Always write standard HTML, CSS, \`style()\`, \`one/ui\` controls, and \`One.*\` services. Never import React Native UI primitives or One v2 / Vite / Metro APIs.
- When an app should look like a Mac, iPhone, or Android app, build its chrome and controls from \`one/macos\` (AppKit), \`one/ios\` (SwiftUI), and \`one/android\` (Compose) components in platform files. See [Native components](${origin}/docs/native-components.md).
- Put heavy CPU work in a top-level \`export async function\` starting with \`'use background'\`.
- Verify changes with \`one check\`, \`one test\`, and \`one verify\`.
- Full single-file reference: ${origin}/llms-full.txt
`
}
