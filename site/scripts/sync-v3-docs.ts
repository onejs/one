import { mkdir, mkdtemp, readdir, readFile, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { $ } from 'bun'

// syncs the package docs into the site’s docs and native reference sections.
// with no path, reads Contrast's origin/landing: the primary checkout stays on main, which trails landing.

const siteRoot = resolve(import.meta.dir, '..')

async function resolveSource(path: string | undefined): Promise<string> {
  if (path) return resolve(path)
  const gitDir = (await $`git -C ${siteRoot} rev-parse --path-format=absolute --git-common-dir`.text()).trim()
  const contrast = resolve(gitDir, '../../contrast')
  await $`git -C ${contrast} fetch -q --no-tags origin +refs/heads/landing:refs/remotes/origin/landing`
  const sha = (await $`git -C ${contrast} rev-parse origin/landing`.text()).trim()
  const dir = await mkdtemp(join(tmpdir(), 'one-v3-docs-'))
  await $`git -C ${contrast} archive ${sha} packages/one-v3/docs | tar -x -C ${dir}`
  console.log('source contrast landing ' + sha)
  return join(dir, 'packages/one-v3/docs')
}

const slugOverrides: Record<string, string> = {
  README: 'introduction',
}

const descriptions: Record<string, string> = {
  introduction:
    'One v3 builds web, iOS, macOS, Android, and Linux apps from one React, HTML, and CSS codebase.',
  'quick-start':
    'Create a One v3 app, explore the starter AGENTS.md and bundled docs, and run dev, build, check, test, verify, and mcp.',
  'app-model':
    'Semantic HTML, One.UI controls, VirtualList, Presence, adaptive native overlays, and the One.UI.* vs One.* split.',
  routing:
    'File routes, configured routes.ts, +ssr/+ssg/+spa render modes, loaders, +api.ts endpoints, native routes, and deployment.',
  markdown:
    'Render static Markdown files with server JSX components in loaders, or stream interactive component blocks in AI replies.',
  typescript:
    'Strict one/tsconfig/app preset, portable JSX and DOM globals, web-only overrides, and one check.',
  styling:
    'Portable CSS, light-dark(), style() atomic classes, Tailwind v4, One.Values motion, and One.Gestures.',
  graphics:
    'WGSL fragment shaders with One.UI.Shader, 2D Skia drawing with One.UI.Canvas and One.UI.Drawing, and 3D with ModelViewer.',
  'stage-and-skins':
    'Canvas-hosted Stage apps, worker embedding, WGSL screen effects, and declarative skin roles.',
  native:
    'Native overlays, One.Purchases, desktop windows, keyboard commands, passkeys, notifications, camera, speech, and native builds.',
  testing:
    'Cross-target one/test SDK, one test runner, one verify web audits, and the zero-dependency one mcp server.',
  upgrade:
    'Step-by-step migration from One v2 (Vite/Metro/React Native) to One v3.',
  benchmarks:
    'Source-verified web, native iOS, and coding-agent benchmark results for One v3.',
}

function rewriteLinks(markdown: string, section: string): string {
  return markdown.replace(
    /\]\((?:(\.{1,2}|native)\/)?([a-z0-9-]+)\.md(#[^)]+)?\)/gi,
    (_match, prefix: string | undefined, name: string, hash = '') => {
      const target = prefix === 'native' ? 'native' : prefix === '..' ? 'docs' : section
      const slug = target === 'docs' ? slugOverrides[name] ?? name : name
      const route = target === 'native' && slug === 'overview' ? '/native' : '/' + target + '/' + slug
      return '](' + route + hash + ')'
    },
  )
}

function rewriteCodeFences(markdown: string): string {
  // mdx-rust fileNameToTitle expects `fileName=...` or standard language fences
  return markdown.replace(/^```(tsx?|css|json)\s+([^\s`]+)$/gm, '```$1 fileName=$2')
}

// a checkout may end the source's lines with `\r\n`; the site's pages end them with `\n`
export function toMdx(section: string, slug: string, source: string): string {
  const raw = source.replace(/\r\n?/g, '\n')
  if (raw.startsWith('---\n')) {
    const end = raw.indexOf('\n---\n', 4)
    if (end >= 0) {
      const bodyStart = end + '\n---\n'.length
      return raw.slice(0, bodyStart) + rewriteLinks(raw.slice(bodyStart), section)
    }
  }

  const lines = raw.trim().split('\n')
  let title = slug
  let bodyLines = lines
  if (lines[0]?.startsWith('# ')) {
    title = lines[0].slice(2).trim()
    bodyLines = lines.slice(1)
    while (bodyLines[0] === '') bodyLines.shift()
  }
  const description = descriptions[slug] ?? title
  const body = rewriteCodeFences(rewriteLinks(bodyLines.join('\n'), section))
  return `---\ntitle: ${JSON.stringify(title)}\ndescription: ${JSON.stringify(description)}\n---\n\n${body}\n`
}

if (import.meta.main) {
  const sourceDir = await resolveSource(process.argv[2] ?? process.env.ONE_V3_DOCS)
  for (const [section, inputDir] of [
    ['docs', sourceDir],
    ['native', join(sourceDir, 'native')],
  ]) {
    const outputDir = join(siteRoot, 'data', section)
    await mkdir(outputDir, { recursive: true })
    const files = (await readdir(inputDir)).filter((name) => name.endsWith('.md')).sort()
    const generated = new Set<string>()
    for (const file of files) {
      const base = file.slice(0, -3)
      const slug = section === 'docs' ? slugOverrides[base] ?? base : base
      const raw = await readFile(join(inputDir, file), 'utf8')
      const output = slug + '.mdx'
      await writeFile(join(outputDir, output), toMdx(section, slug, raw))
      generated.add(output)
    }
    for (const file of await readdir(outputDir)) {
      if (file.endsWith('.mdx') && !generated.has(file)) await rm(join(outputDir, file))
    }
    console.log('synced ' + files.length + ' pages into data/' + section)
  }
}
