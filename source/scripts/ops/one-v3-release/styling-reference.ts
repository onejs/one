// the generated sections of packages/one-v3/docs/styling-reference.md. each
// owns everything between its `## ` heading and the next one; the prose
// around them is written by hand.

type Manifest = {
  css: Record<string, readonly string[]>
  nativeOnlyProperties: readonly string[]
  pseudoClasses: readonly string[]
  pseudoElements: readonly string[]
}

// ordered by what a designer reaches for. a property joins the group with its
// longest matching stem (`margin` takes `margin` and `margin-*`, `text-shadow`
// beats `text`); the rest land in Other, so a new engine property always shows
const groups: readonly (readonly [title: string, stems: readonly string[]])[] = [
  [
    'Layout',
    [
      'display',
      'position',
      'top',
      'right',
      'bottom',
      'left',
      'inset',
      'z-index',
      'float',
      'clear',
      'box-sizing',
      'overflow',
      'visibility',
      'aspect-ratio',
      'contain',
      'content-visibility',
      'isolation',
      'container',
    ],
  ],
  [
    'Flex and grid',
    [
      'flex',
      'order',
      'align',
      'justify',
      'place',
      'gap',
      'row-gap',
      'column-gap',
      'grid',
    ],
  ],
  [
    'Size and spacing',
    [
      'width',
      'height',
      'min-width',
      'min-height',
      'max-width',
      'max-height',
      'inline-size',
      'block-size',
      'min-inline-size',
      'min-block-size',
      'max-inline-size',
      'max-block-size',
      'margin',
      'padding',
    ],
  ],
  [
    'Color and background',
    [
      'color',
      'background',
      'opacity',
      'accent-color',
      'caret-color',
      'mix-blend-mode',
      'image-rendering',
      'object-fit',
      'object-position',
    ],
  ],
  ['Borders and corners', ['border', 'outline', 'corner-shape']],
  [
    'Shadows, filters, clips and masks',
    [
      'box-shadow',
      'text-shadow',
      'filter',
      'backdrop-filter',
      'clip',
      'clip-path',
      'mask',
      '-webkit-box-shadow',
    ],
  ],
  [
    'Text',
    [
      'font',
      'line-height',
      'letter-spacing',
      'word-spacing',
      'text',
      'white-space',
      'hyphens',
      'vertical-align',
      'line-clamp',
      'direction',
      'initial-letter',
      'user-select',
      '-webkit-line-clamp',
      '-webkit-text-fill-color',
      '-webkit-background-clip',
      '-webkit-box-orient',
    ],
  ],
  [
    'Motion',
    [
      'transform',
      'translate',
      'rotate',
      'scale',
      'perspective',
      'backface-visibility',
      'transition',
      'animation',
      'view-transition-name',
    ],
  ],
  [
    'Scroll and touch',
    [
      'scroll',
      'overscroll',
      'scrollbar-width',
      'touch-action',
      'pointer-events',
      'overflow-anchor',
      'field-sizing',
      'app-region',
    ],
  ],
  ['Anchors', ['anchor-name', 'position-anchor', 'position-area', 'position-try']],
  [
    'Lists, tables and generated content',
    [
      'list-style',
      'content',
      'counter',
      'border-collapse',
      'border-spacing',
      'caption-side',
      'table-layout',
      'shape',
    ],
  ],
  ['SVG', ['fill', 'stroke', 'stop', 'r', 'rx', 'ry', 'fr']],
]

const sides = /-(top|right|bottom|left|block|inline)(?:-(start|end))?(?=-|$)/g

// `margin-top` … `margin-inline-end` collapse to `margin-*` when all ten exist
function collapse(names: readonly string[]) {
  const families = new Map<string, string[]>()
  for (const name of names) {
    const family = name.replace(sides, '-*')
    families.set(family, [...(families.get(family) ?? []), name])
  }
  return [...families].flatMap(([family, members]) =>
    family.includes('-*') && members.length === 10 ? [family] : members,
  )
}

const code = (text: string) => '`' + text + '`'

function propertyTables({ css }: Manifest, aliases: ReadonlySet<string>) {
  const byGroup = new Map<string, string[]>()
  for (const name of Object.keys(css)) {
    if (aliases.has(name)) continue
    let best = ['Other', '']
    for (const [title, stems] of groups)
      for (const stem of stems)
        if (
          (name === stem || name.startsWith(stem + '-')) &&
          stem.length > best[1].length
        )
          best = [title, stem]
    byGroup.set(best[0], [...(byGroup.get(best[0]) ?? []), name])
  }
  const lines: string[] = []
  for (const title of [...groups.map(([title]) => title), 'Other']) {
    const names = byGroup.get(title)
    if (!names) continue
    const plain = collapse(names.filter((name) => !css[name]?.length))
    const keyed = names.filter((name) => css[name]?.length)
    lines.push(`### ${title}`, '')
    if (plain.length) lines.push(plain.map(code).join(' '), '')
    const byValues = new Map<string, string[]>()
    for (const name of keyed) {
      const values = css[name]?.join(', ') ?? ''
      byValues.set(values, [...(byValues.get(values) ?? []), name])
    }
    for (const [values, shared] of byValues)
      lines.push(`- ${shared.map(code).join(', ')}: ${values}`)
    if (keyed.length) lines.push('')
  }
  return lines.join('\n')
}

// properties people reach for that the native engine does not read; one
// check reports them in shared code. the list shrinks as the engine grows
const reached = [
  'cursor',
  'will-change',
  'word-break',
  'overflow-wrap',
  'word-wrap',
  'list-style',
  'font-feature-settings',
  'font-stretch',
  'font-kerning',
  'tab-size',
  'writing-mode',
  'scroll-behavior',
  'scrollbar-color',
  'scrollbar-gutter',
  'resize',
  'appearance',
  'zoom',
  'columns',
  'column-count',
  'grid',
  'quotes',
  'text-rendering',
  'text-underline-position',
  'text-decoration-skip-ink',
  'white-space-collapse',
  'text-wrap-mode',
  'border-image-source',
  'offset-path',
  'paint-order',
  'scroll-timeline',
  'view-timeline',
  'animation-range',
  'interpolate-size',
]

export function stylingSections(manifest: Manifest, conditions: ReadonlySet<string>) {
  const aliases = new Set(manifest.nativeOnlyProperties)
  const unsupported = reached.filter((name) => !(name in manifest.css))
  return {
    Properties: [
      '`-*` stands for all ten side forms: `-top`, `-right`, `-bottom`, `-left`, `-block`, `-inline`, and each with `-start` and `-end`. A property followed by values accepts only those keywords on native.',
      '',
      propertyTables(manifest, aliases),
    ].join('\n'),
    Selectors: [
      `Pseudo-classes: ${manifest.pseudoClasses.map((name) => code(':' + name)).join(' ')}`,
      '',
      `Pseudo-elements: ${manifest.pseudoElements.map((name) => code('::' + name)).join(' ')}`,
      '',
      "On Android and iOS a range with `appearance: none` shows the input's own background as its track, and with it on `::-webkit-slider-thumb` too the thumb at that part's size, corners, border, background color and opacity. A thumb with a percentage in its width or height, with a border or corners that differ by side, with a border that is not solid, with a background image, with a background clipped inside its border or with nothing but a shadow to show it stays the platform's, as does the track of a range that `::-webkit-slider-runnable-track` styles, which `one check` reports. Firefox takes a thumb's style from `::-moz-range-thumb` alone.",
      '',
      'Combinators: descendant (space), `>`, `+`, `~`, and nesting with `&`.',
    ].join('\n'),
    'Conditions in style()': [...conditions].map(code).join(' '),
    'Not on native': [
      'Common properties the native engine does not read. `one check` reports them in shared code, so keep them in `*.web.css` or `*.web.tsx`.',
      '',
      unsupported.map(code).join(' '),
    ].join('\n'),
    'Native-only names': [
      'React Native spellings the native engine also reads. Browsers drop them and `one check` reports them in shared files, so write the CSS name instead (`paddingInline`, not `paddingHorizontal`).',
      '',
      [...aliases].sort().map(code).join(' '),
    ].join('\n'),
  }
}

export function applySections(doc: string, sections: Record<string, string>) {
  let out = doc
  for (const [heading, body] of Object.entries(sections)) {
    const start = out.indexOf(`\n## ${heading}\n`)
    if (start < 0) throw new Error(`styling reference has no "## ${heading}" section`)
    const from = start + `\n## ${heading}\n`.length
    const next = out.indexOf('\n## ', from)
    out = `${out.slice(0, from)}\n${body.trim()}\n${next < 0 ? '' : out.slice(next)}`
  }
  return out
}
