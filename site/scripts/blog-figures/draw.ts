// drawing primitives for blog figures. every figure is drawn twice, 720 wide for the
// article column and 360 wide for phones, as a static svg in light colors; the site
// inverts them in dark mode (.post-figure in app.css).

export const ink = '#1d1d1f'
export const soft = '#6e6e73'
export const line = '#c7c7cc'
export const panel = '#f5f5f7'
export const accent = '#b97a00'
export const accentPanel = '#fff3d1'
export const accentLine = '#e0a41a'
export const blue = '#2f6fd0'
export const bluePanel = '#e6effc'

const sans = `-apple-system, BlinkMacSystemFont, 'SF Pro Text', Inter, system-ui, 'Segoe UI', Roboto, Helvetica, Arial, sans-serif`
const mono = `'SF Mono', 'JetBrains Mono', ui-monospace, Menlo, Consolas, monospace`

export type Tone = 'plain' | 'accent' | 'blue' | 'ghost'

const tones: Record<Tone, { fill: string; stroke: string; dash?: string }> = {
  plain: { fill: panel, stroke: line },
  accent: { fill: accentPanel, stroke: accentLine },
  blue: { fill: bluePanel, stroke: blue },
  ghost: { fill: 'none', stroke: line, dash: '4 3' },
}

const escape = (value: string) =>
  value.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')

export type TextOptions = {
  size?: number
  weight?: number
  fill?: string
  anchor?: 'start' | 'middle' | 'end'
  code?: boolean
}

export class Figure {
  readonly parts: string[] = []
  height = 0

  constructor(
    readonly width: number,
    readonly narrow: boolean,
  ) {}

  private grow(y: number) {
    if (y > this.height) this.height = y
  }

  text(x: number, y: number, value: string, options: TextOptions = {}) {
    const { size = 13, weight = 400, fill = ink, anchor = 'start', code = false } = options
    this.parts.push(
      `<text x="${x}" y="${y}" font-size="${size}" font-weight="${weight}" fill="${fill}" text-anchor="${anchor}" font-family="${code ? mono : sans}">${escape(value)}</text>`,
    )
    this.grow(y + size * 0.35)
  }

  // a paragraph of short lines, first baseline at y
  lines(x: number, y: number, values: string[], options: TextOptions & { leading?: number } = {}) {
    const leading = options.leading ?? Math.round((options.size ?? 13) * 1.4)
    values.forEach((value, index) => this.text(x, y + index * leading, value, options))
    return y + values.length * leading
  }

  rect(x: number, y: number, width: number, height: number, tone: Tone = 'plain', radius = 8) {
    const { fill, stroke, dash } = tones[tone]
    this.parts.push(
      `<rect x="${x + 0.5}" y="${y + 0.5}" width="${width - 1}" height="${height - 1}" rx="${radius}" fill="${fill}" stroke="${stroke}"${dash ? ` stroke-dasharray="${dash}"` : ''}/>`,
    )
    this.grow(y + height)
  }

  // a box with a title and optional secondary lines, text inset from the box's left edge
  card(
    x: number,
    y: number,
    width: number,
    height: number,
    title: string,
    detail: string[] = [],
    tone: Tone = 'plain',
    options: { code?: boolean; center?: boolean } = {},
  ) {
    this.rect(x, y, width, height, tone)
    const anchor = options.center ? 'middle' : 'start'
    const tx = options.center ? x + width / 2 : x + 12
    const block = 14 + detail.length * 16
    const top = y + (height - block) / 2 + 12
    this.text(tx, top, title, { weight: 600, anchor, code: options.code })
    detail.forEach((value, index) =>
      this.text(tx, top + 17 + index * 16, value, { size: 12, fill: soft, anchor }),
    )
  }

  line(x1: number, y1: number, x2: number, y2: number, options: { dash?: boolean; color?: string } = {}) {
    this.parts.push(
      `<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="${options.color ?? soft}" stroke-width="1.25"${options.dash ? ' stroke-dasharray="4 3"' : ''}/>`,
    )
    this.grow(Math.max(y1, y2))
  }

  arrow(x1: number, y1: number, x2: number, y2: number, options: { dash?: boolean; color?: string } = {}) {
    const color = options.color ?? soft
    const angle = Math.atan2(y2 - y1, x2 - x1)
    const head = 6
    const bx = x2 - Math.cos(angle) * head
    const by = y2 - Math.sin(angle) * head
    const px = Math.sin(angle) * (head * 0.55)
    const py = -Math.cos(angle) * (head * 0.55)
    this.line(x1, y1, bx, by, options)
    this.parts.push(
      `<path d="M${x2} ${y2} L${(bx + px).toFixed(1)} ${(by + py).toFixed(1)} L${(bx - px).toFixed(1)} ${(by - py).toFixed(1)} Z" fill="${color}"/>`,
    )
  }

  // horizontal bars sharing one scale. the label sits above its bar so the bars
  // start at the figure's left edge.
  bars(
    y: number,
    rows: { label: string; value: number; display: string; tone?: Tone }[],
    options: { max?: number; unit?: string } = {},
  ) {
    const max = options.max ?? Math.max(...rows.map((row) => row.value))
    const gutter = this.narrow ? 76 : 96
    const span = this.width - gutter
    let at = y
    for (const row of rows) {
      this.text(0, at + 12, row.label, { size: 12.5, fill: row.tone === 'accent' ? ink : soft, weight: row.tone === 'accent' ? 600 : 400 })
      const width = Math.max(3, (row.value / max) * span)
      const { fill, stroke } = tones[row.tone ?? 'plain']
      this.parts.push(
        `<rect x="0.5" y="${at + 19.5}" width="${width.toFixed(1)}" height="15" rx="4" fill="${row.tone === 'accent' ? accentLine : fill}" stroke="${row.tone === 'accent' ? accentLine : stroke}"/>`,
      )
      this.text(width + 8, at + 31.5, row.display, { size: 12.5, weight: 600, code: true })
      at += 46
    }
    this.grow(at - 8)
    return at
  }

  svg() {
    const height = Math.ceil(this.height + 2)
    return {
      height,
      source: `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${this.width} ${height}" width="${this.width}" height="${height}" role="img">\n${this.parts.join('\n')}\n</svg>\n`,
    }
  }
}

export type Draw = (figure: Figure) => void
