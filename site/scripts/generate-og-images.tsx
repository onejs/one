#!/usr/bin/env bun

/**
 * generates per-page og images at build time for every content section, plus the
 * homepage default card (public/og.jpg).
 * design: light warm tan field (#e5ddcd), ONE wordmark top-left, Console Square title.
 *
 * blog cards land in public/og/<slug>.png, the rest in public/og/<section>/<slug>.png.
 * skips images that already exist; pass --force to regenerate (needed when titles change).
 */

import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, parse } from 'node:path'

import matter from 'gray-matter'
import satori from 'satori'
import sharp from 'sharp'

import { getExcerpt } from '../features/docs/getExcerpt'

const cwd = process.cwd()
const publicDir = join(cwd, 'public')

const OG_WIDTH = 1200
const OG_HEIGHT = 630
const RENDER_SCALE = 2

// light hero palette matching the homepage
const TAN = '#e5ddcd'
const INK = '#141208'
const BODY = '#3f3b33'
const MUTED = '#665f53'
const HAIRLINE = 'rgba(20, 18, 8, 0.12)'

const SECTIONS = [
  { name: 'blog', dir: join('data', 'blog'), out: '', eyebrow: 'Blog', meta: true },
  { name: 'docs', dir: join('data', 'docs'), out: 'docs', eyebrow: 'Docs', meta: false },
  {
    name: 'native',
    dir: join('data', 'native'),
    out: 'native',
    eyebrow: 'One Native',
    meta: false,
  },
  { name: 'plans', dir: join('data', 'plans'), out: 'plans', eyebrow: 'Plans', meta: false },
] as const

const consoleSquareBold = readFileSync(join(import.meta.dir, 'console-square-latin-bold.woff'))

let interRegular: Buffer | null = null
let interSemiBold: Buffer | null = null

async function loadFonts() {
  if (!interRegular) {
    const res = await fetch(
      'https://cdn.jsdelivr.net/npm/@fontsource/inter@5.1.1/files/inter-latin-400-normal.woff'
    )
    interRegular = Buffer.from(await res.arrayBuffer())
  }
  if (!interSemiBold) {
    const res = await fetch(
      'https://cdn.jsdelivr.net/npm/@fontsource/inter@5.1.1/files/inter-latin-600-normal.woff'
    )
    interSemiBold = Buffer.from(await res.arrayBuffer())
  }
  return { interRegular, interSemiBold }
}

// ONE wordmark in ink (#141208) with flat yellow ball (#eab308) and real hole
const oneWordmarkSvg = `<svg viewBox="-2 -10 1879 420" xmlns="http://www.w3.org/2000/svg" fill="${INK}">
  <path fill-rule="evenodd" d="M0 152.5A142.5 142.5 0 0 1 142.5 10L313.5 10A142.5 142.5 0 0 1 456 152.5L456 247.5A142.5 142.5 0 0 1 313.5 390L142.5 390A142.5 142.5 0 0 1 0 247.5ZM152 97.4A58.9 58.9 0 0 0 93.1 156.3L93.1 243.7A58.9 58.9 0 0 0 152 302.6L304 302.6A58.9 58.9 0 0 0 362.9 243.7L362.9 156.3A58.9 58.9 0 0 0 304 97.4Z" />
  <path d="M504 51.8A41.8 41.8 0 0 1 545.8 10L577.29 10A57 57 0 0 1 617.59 26.69L828.39 237.49A4.75 4.75 0 0 0 836.5 234.13L836.5 51.8A41.8 41.8 0 0 1 878.3 10L889.7 10A41.8 41.8 0 0 1 931.5 51.8L931.5 348.2A41.8 41.8 0 0 1 889.7 390L858.21 390A57 57 0 0 1 817.91 373.31L607.11 162.51A4.75 4.75 0 0 0 599 165.87L599 348.2A41.8 41.8 0 0 1 557.2 390L545.8 390A41.8 41.8 0 0 1 504 348.2Z" />
  <path d="M979.5 152.5A142.5 142.5 0 0 1 1122 10L1349.05 10A41.8 41.8 0 0 1 1390.85 51.8L1390.85 61.3A41.8 41.8 0 0 1 1349.05 103.1L1101.57 103.1A25.17 25.17 0 0 0 1076.4 128.27A25.17 25.17 0 0 0 1101.57 153.45L1331.95 153.45A41.8 41.8 0 0 1 1373.75 195.25L1373.75 204.75A41.8 41.8 0 0 1 1331.95 246.55L1101.57 246.55A25.17 25.17 0 0 0 1076.4 271.72A25.17 25.17 0 0 0 1101.57 296.9L1349.05 296.9A41.8 41.8 0 0 1 1390.85 338.7L1390.85 348.2A41.8 41.8 0 0 1 1349.05 390L1122 390A142.5 142.5 0 0 1 979.5 247.5Z" />
  <path fill-rule="evenodd" fill="#eab308" d="M1458.85 200A208 208 0 1 1 1874.85 200A208 208 0 1 1 1458.85 200ZM1579.85 158A87 87 0 1 0 1753.85 158A87 87 0 1 0 1579.85 158Z" />
  <path transform="translate(1319.8 -93.9) scale(1.1)" d="M299.32294,286 L339.7951,281.25 C342.598367,279.138889 344,276.324074 344,272.805556 C344,269.287037 342.247958,267 338.743875,265.944444 L329.282851,265.944444 L321.398664,178.333333 C320.347439,173.055556 318.244989,172 312.988864,172 C307.732739,172 305.63029,173.583333 304.053452,175.166667 C302.476615,176.75 302.476615,182.555556 301.951002,183.611111 C301.42539,184.666667 291.438753,188.361111 287.759465,189.944444 C284.080178,191.527778 284.080178,201.555556 287.759465,203.666667 C291.438753,205.777778 298.271715,202.083333 301.42539,204.722222 L307.207127,267.527778 C299.339925,268.871363 294.784617,270.102844 293.541203,271.222222 C291.676081,272.901289 290.91314,274.388889 291.438753,279.666667 C291.789161,283.185185 294.417223,285.296296 299.32294,286 Z" />
</svg>`

const oneWordmarkDataUrl = `data:image/svg+xml;base64,${Buffer.from(oneWordmarkSvg).toString('base64')}`

type CardCopy = {
  title: string
  description?: string
  by?: string
  publishedAt?: string
}

async function generateOgImage(
  ogPath: string,
  copy: CardCopy,
  opts: { eyebrow: string | null; meta: boolean; format?: 'png' | 'jpg'; titleSize?: number }
): Promise<boolean> {
  const force = process.argv.includes('--force')

  if (!force && existsSync(ogPath)) {
    return false
  }

  const fonts = await loadFonts()
  const s = RENDER_SCALE
  const titleSize = opts.titleSize ?? (copy.title.length > 36 ? 56 : 68)
  const trimmedDesc =
    copy.description && copy.description.length > 170
      ? `${copy.description.slice(0, 167).trimEnd()}…`
      : copy.description

  const svg = await satori(
    <div
      style={{
        width: '100%',
        height: '100%',
        display: 'flex',
        flexDirection: 'column',
        justifyContent: 'space-between',
        backgroundColor: TAN,
        fontFamily: 'Inter',
        padding: `${56 * s}px ${64 * s}px`,
        position: 'relative',
      }}
    >
      {/* top bar: ONE wordmark left, section eyebrow right */}
      <div
        style={{
          display: 'flex',
          alignItems: 'center',
          justifyContent: 'space-between',
          paddingBottom: 28 * s,
          borderBottom: `${1.5 * s}px solid ${HAIRLINE}`,
        }}
      >
        <img
          src={oneWordmarkDataUrl}
          width={Math.round((44 * s * 1879) / 420)}
          height={44 * s}
        />
        {opts.eyebrow && (
          <div
            style={{
              fontSize: 22 * s,
              fontWeight: 600,
              color: MUTED,
              letterSpacing: '0.08em',
              textTransform: 'uppercase',
            }}
          >
            {opts.eyebrow}
          </div>
        )}
      </div>

      {/* bottom content: Console Square title + body description */}
      <div
        style={{
          display: 'flex',
          flexDirection: 'column',
          gap: 18 * s,
          paddingBottom: 6 * s,
        }}
      >
        <div
          style={{
            fontFamily: 'Console Square',
            fontSize: titleSize * s,
            fontWeight: 700,
            color: INK,
            lineHeight: 1.08,
            maxWidth: 980 * s,
            letterSpacing: `${-1.5 * s}px`,
          }}
        >
          {copy.title}
        </div>

        {trimmedDesc && (
          <div
            style={{
              fontSize: 27 * s,
              fontWeight: 400,
              color: BODY,
              lineHeight: 1.38,
              maxWidth: 880 * s,
            }}
          >
            {trimmedDesc}
          </div>
        )}

        {opts.meta && (copy.by || copy.publishedAt) && (
          <div
            style={{
              display: 'flex',
              fontSize: 22 * s,
              fontWeight: 600,
              color: MUTED,
              gap: 14 * s,
              marginTop: 6 * s,
            }}
          >
            {copy.by && <span>Nate Wienert</span>}
            {copy.by && copy.publishedAt && <span>·</span>}
            {copy.publishedAt && (
              <span>
                {new Date(copy.publishedAt).toLocaleDateString('en-US', {
                  year: 'numeric',
                  timeZone: 'UTC',
                  month: 'long',
                  day: 'numeric',
                })}
              </span>
            )}
          </div>
        )}
      </div>
    </div>,
    {
      width: OG_WIDTH * RENDER_SCALE,
      height: OG_HEIGHT * RENDER_SCALE,
      fonts: [
        {
          name: 'Console Square',
          data: consoleSquareBold,
          weight: 700,
          style: 'normal' as const,
        },
        {
          name: 'Inter',
          data: fonts.interRegular!,
          weight: 400,
          style: 'normal' as const,
        },
        {
          name: 'Inter',
          data: fonts.interSemiBold!,
          weight: 600,
          style: 'normal' as const,
        },
      ],
    }
  )

  const pipeline = sharp(Buffer.from(svg)).resize(OG_WIDTH, OG_HEIGHT)
  const outBuffer =
    opts.format === 'jpg'
      ? await pipeline.jpeg({ quality: 92 }).toBuffer()
      : await pipeline.png({ quality: 100 }).toBuffer()
  writeFileSync(ogPath, outBuffer)
  return true
}

console.info()
console.info('🖼️  Generate OG Images')
console.info()

let ogGenerated = 0

if (
  await generateOgImage(
    join(publicDir, 'og.jpg'),
    {
      title: 'Web apps, more native than native.',
      description:
        'The world’s fastest cross-platform framework. Fully native UI and every native API from React DOM and CSS.',
    },
    { eyebrow: 'onestack.dev', meta: false, format: 'jpg', titleSize: 74 }
  )
) {
  ogGenerated++
  console.info('  ✓ og.jpg - generated')
}

for (const section of SECTIONS) {
  const contentDir = join(cwd, section.dir)
  if (!existsSync(contentDir)) {
    console.info(`No ${section.dir} directory found`)
    continue
  }

  const ogDir = join(publicDir, 'og', section.out)
  if (!existsSync(ogDir)) mkdirSync(ogDir, { recursive: true })

  const posts = readdirSync(contentDir).filter((f) => f.endsWith('.mdx'))

  for (const file of posts) {
    const slug = parse(file).name
    const { data } = matter(readFileSync(join(contentDir, file), 'utf-8'))

    if (data.draft === true || data.draft === 'true') {
      console.info(`  ⊘ ${section.name}/${slug} - draft, skipped`)
      continue
    }

    const description =
      typeof data.description === 'string' && data.description
        ? data.description
        : getExcerpt(section.dir, slug)

    const generated = await generateOgImage(
      join(ogDir, `${slug}.png`),
      {
        title: String(data.title || data.description || slug),
        description,
        by: typeof data.by === 'string' ? data.by : undefined,
        publishedAt: data.publishedAt ? String(data.publishedAt) : undefined,
      },
      { eyebrow: section.eyebrow, meta: section.meta }
    )
    if (generated) {
      ogGenerated++
      console.info(`  ✓ ${section.name}/${slug} - generated`)
    } else {
      console.info(`  ✓ ${section.name}/${slug} - already exists`)
    }
  }
}

console.info()
console.info(`✓ ${ogGenerated} og images generated`)
console.info()
