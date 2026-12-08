// figures for data/blog/version-three.mdx. run: bun scripts/blog-figures/version-three.ts
import { mkdir } from 'node:fs/promises'
import { join } from 'node:path'
import { type Draw, Figure, type Tone, accent, ink, soft } from './draw'

type Step = { title: string; detail?: string[]; tone?: Tone; code?: boolean }

// a chain of cards: left to right in the article column, top to bottom on a phone
function flow(figure: Figure, y: number, steps: Step[], options: { height?: number; gap?: number } = {}) {
  const gap = options.gap ?? (figure.narrow ? 18 : 22)
  if (figure.narrow) {
    let at = y
    for (const [index, step] of steps.entries()) {
      const height = options.height ?? 30 + (step.detail?.length ?? 0) * 16 + 14
      figure.card(0, at, figure.width, height, step.title, step.detail, step.tone, { code: step.code })
      at += height
      if (index < steps.length - 1) {
        figure.arrow(20, at + 2, 20, at + gap - 2)
        at += gap
      }
    }
    return at
  }
  const width = (figure.width - gap * (steps.length - 1)) / steps.length
  const height = options.height ?? 30 + Math.max(...steps.map((step) => step.detail?.length ?? 0)) * 16 + 14
  steps.forEach((step, index) => {
    const x = index * (width + gap)
    figure.card(x, y, width, height, step.title, step.detail, step.tone, { code: step.code })
    if (index < steps.length - 1) figure.arrow(x + width + 3, y + height / 2, x + width + gap - 3, y + height / 2)
  })
  return y + height
}

// rows of equal cards in two columns, or one column on a phone
function columns(figure: Figure, y: number, heads: [string, string], rows: [Step, Step][]) {
  const gap = 24
  const width = figure.narrow ? figure.width : (figure.width - gap) / 2
  const rowHeight = 50
  const draw = (x: number, top: number, head: string, side: 0 | 1) => {
    figure.text(x, top + 12, head, { weight: 600, size: 14 })
    let at = top + 24
    for (const row of rows) {
      const step = row[side]
      figure.card(x, at, width, rowHeight, step.title, step.detail, step.tone)
      at += rowHeight + 8
    }
    return at
  }
  if (figure.narrow) {
    const next = draw(0, y, heads[0], 0)
    return draw(0, next + 14, heads[1], 1)
  }
  draw(0, y, heads[0], 0)
  return draw(width + gap, y, heads[1], 1)
}

const figures: Record<string, Draw> = {
  stack(figure) {
    columns(
      figure,
      0,
      ['One v2', 'One v3'],
      [
        [
          { title: 'React', detail: ['react-reconciler and React Native’s renderer'] },
          { title: 'React', detail: ['One’s renderer behind the same React API'], tone: 'accent' },
        ],
        [
          { title: 'Fabric', detail: ['shadow tree, view managers, a second Yoga'] },
          { title: 'One core (C++)', detail: ['nodes, CSS, layout, gestures, frame loop'], tone: 'accent' },
        ],
        [
          { title: 'Hermes', detail: ['bytecode in an interpreter'] },
          { title: 'Bun JavaScriptCore', detail: ['machine code, compiled at build time'], tone: 'accent' },
        ],
        [
          { title: 'Vite and Metro', detail: ['one bundler per target'] },
          { title: 'Bun', detail: ['one bundler for web and native'], tone: 'accent' },
        ],
        [
          { title: 'Platform views', detail: ['UIKit and Android views'] },
          { title: 'Platform views', detail: ['UIKit, SwiftUI, AppKit, Compose, GTK'] },
        ],
      ],
    )
  },

  handle(figure) {
    const fields: { label: string; bits: string; share: number; tone: Tone; note: string }[] = [
      { label: 'unused', bits: '63 … 53', share: 11, tone: 'ghost', note: '11 bits, always zero' },
      { label: 'generation', bits: '52 … 32', share: 21, tone: 'accent', note: '21 bits, bumped on release' },
      { label: 'slot', bits: '31 … 0', share: 32, tone: 'plain', note: '32 bits, index into the node table' },
    ]
    if (figure.narrow) {
      let at = 0
      for (const field of fields) {
        figure.card(0, at, figure.width, 52, field.label, [`bits ${field.bits} · ${field.note}`], field.tone, { code: true })
        at += 60
      }
      figure.text(0, at + 12, 'generation + slot = 53 bits, exact in a JavaScript number', { size: 12.5, fill: soft })
      return
    }
    figure.text(0, 12, 'peach_node (uint64)', { code: true, size: 12.5, fill: soft })
    const widths = [132, 232, 356]
    let x = 0
    fields.forEach((field, index) => {
      const width = widths[index]!
      figure.rect(x, 24, width, 44, field.tone, index === 0 ? 8 : 8)
      figure.text(x + 12, 51, field.label, { weight: 600, code: true })
      figure.text(x + width - 12, 51, field.bits, { size: 12, fill: soft, anchor: 'end', code: true })
      figure.text(x + 12, 88, field.note, { size: 12, fill: soft })
      x += width
    })
    figure.line(132, 104, 720, 104, { color: accent })
    figure.line(132, 100, 132, 108, { color: accent })
    figure.line(719.5, 100, 719.5, 108, { color: accent })
    figure.text(132, 124, '53 bits: every handle is an exact JavaScript number', { size: 12.5, fill: ink })
  },

  commit(figure) {
    const bottom = flow(figure, 0, [
      { title: 'React commit', detail: ['hundreds of mutations'] },
      { title: 'One buffer', detail: ['12-word rows and a payload,', 'handed over in one call'], tone: 'accent' },
      { title: 'Checked', detail: ['the whole batch,', 'against an overlay'] },
      { title: 'Written', detail: ['or nothing changes'] },
    ])
    const top = bottom + 34
    figure.text(0, top, 'one row, twelve 32-bit words', { size: 12.5, fill: soft })
    const cells: [string, string, number][] = [
      ['0', 'op', 1],
      ['1–2', 'node', 2],
      ['3–4', 'parent', 2],
      ['5–6', 'previous sibling', 2],
      ['7–8', 'next sibling', 2],
      ['9–10', 'payload', 2],
      ['11', 'value', 1],
    ]
    if (figure.narrow) {
      let at = top + 12
      for (const [words, label] of cells) {
        figure.rect(0, at, figure.width, 28, words === '0' ? 'accent' : 'plain', 6)
        figure.text(12, at + 18.5, label, { size: 12.5 })
        figure.text(figure.width - 12, at + 18.5, words, { size: 12, fill: soft, anchor: 'end', code: true })
        at += 32
      }
      return
    }
    const unit = figure.width / 12
    let x = 0
    for (const [words, label, span] of cells) {
      const width = unit * span
      figure.rect(x, top + 12, width, 40, words === '0' ? 'accent' : 'plain', 6)
      figure.text(x + width / 2, top + 30, words, { size: 11.5, fill: soft, anchor: 'middle', code: true })
      figure.text(x + width / 2, top + 45, label, { size: 11.5, anchor: 'middle' })
      x += width
    }
  },

  frame(figure) {
    const half = figure.narrow ? figure.width : (figure.width - 16) / 2
    figure.text(0, 12, 'FrameRecord, 128 bytes of shared memory', { size: 12.5, fill: soft })
    figure.card(0, 24, half, 76, 'cache line 0', ['written by the display tick', 'frame N, time T, deadline, seqlock'], 'accent')
    const second = figure.narrow ? [0, 108] : [half + 16, 24]
    figure.card(second[0]!, second[1]!, half, 76, 'cache line 1', ['written by producers', 'demand bits, answers, late count'])
    const top = (figure.narrow ? 108 + 76 : 100) + 34
    figure.text(0, top, 'frame N, the same order every time', { size: 12.5, fill: soft })
    const steps = ['tick', 'input', 'app and shell', 'animation, scroll', 'layout', 'paint', 'present']
    if (figure.narrow) {
      flow(figure, top + 12, steps.map((title, index) => ({ title, tone: index === 0 ? 'accent' : 'plain' })), { height: 34, gap: 14 })
      return
    }
    const widths = [58, 64, 116, 138, 72, 66, 80]
    const gap = (figure.width - widths.reduce((sum, width) => sum + width, 0)) / (steps.length - 1)
    let x = 0
    steps.forEach((title, index) => {
      const width = widths[index]!
      figure.card(x, top + 12, width, 36, title, [], index === 0 ? 'accent' : 'plain', { center: true })
      if (index < steps.length - 1) figure.arrow(x + width + 3, top + 30, x + width + gap - 3, top + 30)
      x += width + gap
    })
  },
  aot(figure) {
    flow(figure, 0, [
      { title: 'Your TypeScript', detail: ['with its types, plus', 'typed React'] },
      { title: 'bun compile', detail: ['at build time, for the', 'exact runtime it ships'], tone: 'accent', code: true },
      { title: 'Machine code', detail: ['a section of the', 'signed binary'] },
      { title: 'JavaScriptCore', detail: ['runs it with no JIT', 'and no interpreter'] },
    ])
  },

  'aot-speed'(figure) {
    figure.text(0, 12, figure.narrow ? '1,000-row list, mount and unmount' : 'Mount and unmount a 1,000-row list, milliseconds per operation', { size: 12.5, fill: soft })
    figure.bars(26, [
      { label: 'Interpreted, JIT off', value: 4.93, display: '4.93 ms' },
      { label: 'Compiled ahead of time, JIT off', value: 0.492, display: '0.49 ms', tone: 'accent' },
      { label: 'JIT on (not allowed on iOS)', value: 0.576, display: '0.58 ms' },
    ])
  },

  ota(figure) {
    type Node = { id: string; x: number; y: number; w: number; source?: boolean }
    const h = 36
    const nodes: Node[] = figure.narrow
      ? [
          { id: 'app.tsx', x: 0, y: 0, w: 170, source: true },
          { id: 'feed.tsx', x: 0, y: 70, w: 170, source: true },
          { id: 'settings.tsx', x: 190, y: 70, w: 170 },
          { id: 'row.tsx', x: 0, y: 140, w: 112, source: true },
          { id: 'format.ts', x: 124, y: 140, w: 112 },
          { id: 'theme.ts', x: 248, y: 140, w: 112 },
        ]
      : [
          { id: 'app.tsx', x: 0, y: 62, w: 180, source: true },
          { id: 'feed.tsx', x: 270, y: 20, w: 180, source: true },
          { id: 'settings.tsx', x: 270, y: 104, w: 180 },
          { id: 'row.tsx', x: 540, y: 0, w: 180, source: true },
          { id: 'format.ts', x: 540, y: 62, w: 180 },
          { id: 'theme.ts', x: 540, y: 124, w: 180 },
        ]
    const edges: [string, string][] = [
      ['app.tsx', 'feed.tsx'],
      ['app.tsx', 'settings.tsx'],
      ['feed.tsx', 'row.tsx'],
      ['feed.tsx', 'format.ts'],
      ['settings.tsx', 'format.ts'],
      ['settings.tsx', 'theme.ts'],
    ]
    const find = (id: string) => nodes.find((node) => node.id === id)!
    for (const [from, to] of edges) {
      const a = find(from)
      const b = find(to)
      if (figure.narrow) figure.arrow(a.x + a.w / 2, a.y + h + 2, b.x + b.w / 2, b.y - 3)
      else figure.arrow(a.x + a.w + 3, a.y + h / 2, b.x - 3, b.y + h / 2)
    }
    for (const node of nodes) {
      figure.rect(node.x, node.y, node.w, h, node.source ? 'accent' : 'plain')
      figure.text(node.x + 12, node.y + 22.5, node.id, { code: true, size: 12.5, weight: node.id === 'row.tsx' ? 700 : 400 })
      if (node.id === 'row.tsx' && !figure.narrow) figure.text(node.x + node.w - 12, node.y + 22.5, 'changed', { size: 11.5, fill: soft, anchor: 'end' })
    }
    const y = figure.narrow ? 200 : 184
    figure.rect(0, y, 14, 14, 'accent', 4)
    figure.text(22, y + 11.5, 'runs as source after the update', { size: 12.5, fill: soft })
    const second = figure.narrow ? [0, y + 24] : [250, y]
    figure.rect(second[0]!, second[1]!, 14, 14, 'plain', 4)
    figure.text(second[0]! + 22, second[1]! + 11.5, 'stays compiled', { size: 12.5, fill: soft })
  },
  fling(figure) {
    figure.text(0, 12, figure.narrow ? 'Frame callback p95 during a fling, ms' : 'Frame callback p95 during a 24,000 pt/s fling, milliseconds', { size: 12.5, fill: soft })
    const max = 16.05
    const gutter = figure.narrow ? 76 : 96
    const mark = (8.33 / max) * (figure.width - gutter)
    figure.line(mark, 22, mark, 204, { dash: true, color: accent })
    figure.bars(26, [
      { label: 'One, forward', value: 8.47, display: '8.47 ms', tone: 'accent' },
      { label: 'Exact, forward', value: 15.35, display: figure.narrow ? '14.7–16.0' : '14.7 to 16.0 ms' },
      { label: 'One, backward', value: 8.47, display: '8.47 ms', tone: 'accent' },
      { label: 'Exact, backward', value: 11.66, display: figure.narrow ? '11.6–11.8' : '11.6 to 11.8 ms' },
    ], { max })
    figure.text(mark + 6, 218, '8.33 ms, one refresh', { size: 11.5, fill: accent })
  },
  lazy(figure) {
    const cells = ['f', 'f', 'e', 'f', 'e', 'e', 'f', 'e', 'f', 'e']
    if (figure.narrow) {
      figure.card(0, 0, figure.width, 52, 'Startup module', ['about 0.7 MB compressed'])
      figure.text(0, 78, 'shared function table', { size: 12.5, fill: soft })
      const size = figure.width / cells.length
      cells.forEach((kind, index) => figure.rect(index * size, 88, size, 30, kind === 'f' ? 'plain' : index === 4 ? 'accent' : 'ghost', 5))
      figure.arrow(4.5 * size, 122, 4.5 * size, 148)
      figure.card(0, 150, figure.width, 66, 'First call to an empty slot', ['fetch that slot’s slice, instantiate it,', 'patch the table'], 'accent')
      figure.card(0, 230, figure.width, 52, '160+ deferred slices', ['about 256 KiB each, loaded when called'])
      return
    }
    figure.card(0, 0, 190, 66, 'Startup module', ['about 0.7 MB compressed'])
    figure.text(230, 12, 'shared function table', { size: 12.5, fill: soft })
    const size = 26
    cells.forEach((kind, index) => figure.rect(230 + index * size, 22, size, 30, kind === 'f' ? 'plain' : index === 4 ? 'accent' : 'ghost', 5))
    figure.card(530, 0, 190, 66, '160+ deferred slices', ['about 256 KiB each'])
    figure.arrow(230 + 4.5 * size, 56, 230 + 4.5 * size, 100)
    figure.card(0, 104, 720, 52, 'First call to an empty slot', ['fetch the slice that owns it, instantiate it and patch the table. Later calls are plain lookups.'], 'accent')
    figure.arrow(625, 70, 625, 100)
  },
  markdown(figure) {
    const blocks: [string, boolean][] = [
      ['## Setup', true],
      ['Install the package and run the dev server.', true],
      ['```sh … ```', true],
      ['The second step is to open the **sim', false],
    ]
    const width = figure.narrow ? figure.width : 430
    let at = 0
    for (const [label, sealed] of blocks) {
      figure.rect(0, at, width, 34, sealed ? 'plain' : 'accent', 6)
      figure.text(12, at + 21.5, figure.narrow && label.length > 40 ? `${label.slice(0, 38)}…` : label, { code: true, size: 12 })
      at += 40
    }
    if (figure.narrow) {
      figure.text(0, at + 12, 'sealed blocks: parsed once, nodes kept', { size: 12.5, fill: soft })
      figure.text(0, at + 32, 'open tail: parsed again on each token', { size: 12.5, fill: accent })
      return
    }
    figure.line(450, 4, 450, 110, { color: soft })
    figure.text(462, 50, 'sealed', { weight: 600 })
    figure.text(462, 68, 'parsed once, nodes kept', { size: 12, fill: soft })
    figure.line(450, 124, 450, 150, { color: accent })
    figure.text(462, 134, 'open tail', { weight: 600 })
    figure.text(462, 152, 'parsed again on each token', { size: 12, fill: soft })
  },
  memory(figure) {
    figure.text(0, 12, 'Photo list, MB five seconds after launch', { size: 12.5, fill: soft })
    const next = figure.bars(26, [
      { label: 'One, before', value: 36, display: '35 to 37 MB' },
      { label: 'One, now', value: 30.2, display: '30.2 MB', tone: 'accent' },
      { label: 'UIKit', value: 33.7, display: '33.7 MB' },
    ], { max: 37 })
    figure.text(0, next + 18, '5,000-row list, MB five seconds after launch', { size: 12.5, fill: soft })
    figure.bars(next + 32, [
      { label: 'One, before', value: 30.3, display: '30.3 MB' },
      { label: 'One, now', value: 28.3, display: '28.0 to 28.6 MB', tone: 'accent' },
      { label: 'Exact', value: 19.5, display: '19.5 MB' },
      { label: 'UIKit', value: 13.6, display: '13.3 to 13.9 MB' },
    ], { max: 37 })
  },

  quotes(figure) {
    figure.text(0, 12, figure.narrow ? 'CPU at 1,000 updates a second' : 'CPU at 1,000 updates a second, percent of one core', { size: 12.5, fill: soft })
    figure.bars(26, [
      { label: 'One', value: 32.15, display: '32%', tone: 'accent' },
      { label: 'Native Shell', value: 84.82, display: '85%' },
    ], { max: 100 })
  },
  css(figure) {
    flow(figure, 0, [
      { title: 'Stylesheets', detail: ['CSS files, Tailwind,', 'style() calls'] },
      { title: 'Binary rule set', detail: ['compiled by Bun', 'at build time'], tone: 'accent' },
      { title: 'Match and compute', detail: ['in the core: buckets,', 'Bloom filter, sharing'] },
      { title: 'Style records', detail: ['the same records an', 'inline style writes'] },
    ])
  },
}

const out = join(import.meta.dir, '../../public/blog/version-three')
await mkdir(out, { recursive: true })
const sizes: Record<string, { height: number; narrowHeight: number }> = {}
for (const [name, draw] of Object.entries(figures)) {
  const wide = new Figure(720, false)
  draw(wide)
  const narrow = new Figure(360, true)
  draw(narrow)
  const a = wide.svg()
  const b = narrow.svg()
  await Bun.write(join(out, `${name}.svg`), a.source)
  await Bun.write(join(out, `${name}-narrow.svg`), b.source)
  sizes[`version-three/${name}`] = { height: a.height, narrowHeight: b.height }
}
await Bun.write(join(import.meta.dir, '../../features/blog/figures.json'), `${JSON.stringify(sizes, null, 2)}\n`)
console.log(sizes)
