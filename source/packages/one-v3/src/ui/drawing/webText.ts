import {
  FontSlant,
  TextAlign,
  type DrawingContext,
  type Paragraph,
  type ParagraphBuilder,
  type ParagraphStyle,
  type TextStyle,
} from './contract'
import { Canvas2DContext, RecordingContext } from './webContext'
import { cssColor, type Context2D } from './webPaint'

type Style = {
  font: string
  color: string
  letterSpacing: string
  ascent: number
  descent: number
}
type Piece = {
  text: string
  style: Style
  width: number
  kind: 'word' | 'space' | 'break'
}
type Line = {
  pieces: Piece[]
  // the width without trailing spaces, which Skia leaves out of alignment
  width: number
  advance: number
  ascent: number
  descent: number
  baseline: number
  left: number
}

let measurer: OffscreenCanvasRenderingContext2D | undefined
function measure(style: Style, text: string) {
  measurer ??= new OffscreenCanvas(1, 1).getContext('2d')!
  measurer.font = style.font
  measurer.letterSpacing = style.letterSpacing
  return measurer.measureText(text)
}

const genericFamilies = new Set([
  'serif',
  'sans-serif',
  'monospace',
  'cursive',
  'fantasy',
  'system-ui',
  'ui-serif',
  'ui-sans-serif',
  'ui-monospace',
  'ui-rounded',
])

// Skia's defaults: 14px sans-serif
function resolve(style: TextStyle): Style {
  const size = style.fontSize ?? 14
  const slant = style.fontStyle?.slant
  const families = (style.fontFamilies?.length ? style.fontFamilies : ['sans-serif'])
    .map((name) => (genericFamilies.has(name) ? name : JSON.stringify(name)))
    .join(', ')
  const resolved: Style = {
    font: `${slant === FontSlant.Italic ? 'italic ' : slant === FontSlant.Oblique ? 'oblique ' : ''}${style.fontStyle?.weight ?? 400} ${size}px ${families}`,
    color: cssColor(style.color),
    letterSpacing: `${style.letterSpacing ?? 0}px`,
    ascent: 0,
    descent: 0,
  }
  const metrics = measure(resolved, '')
  const ascent = metrics.fontBoundingBoxAscent
  const descent = metrics.fontBoundingBoxDescent
  // a height multiplier sets the line to fontSize times it, split in the font's proportions
  const scale = style.heightMultiplier
    ? (style.heightMultiplier * size) / (ascent + descent)
    : 1
  resolved.ascent = ascent * scale
  resolved.descent = descent * scale
  return resolved
}

// constructing a segmenter loads ICU break data, so the first paragraph pays for it
let graphemes: Intl.Segmenter | undefined
const split = (text: string) =>
  Array.from(
    (graphemes ??= new Intl.Segmenter(undefined, { granularity: 'grapheme' })).segment(
      text,
    ),
    (part) => part.segment,
  )

class WebParagraph implements Paragraph {
  #pieces: Piece[]
  #base: Style
  #style: ParagraphStyle
  #lines: Line[] = []
  #width = 0

  constructor(pieces: Piece[], base: Style, style: ParagraphStyle) {
    this.#pieces = pieces
    this.#base = base
    this.#style = style
  }

  // greedy breaking at spaces and newlines; a word wider than the line breaks
  // between graphemes
  layout(width: number) {
    this.#width = width
    const lines: Line[] = []
    let line = this.#line()
    const add = (piece: Piece) => {
      line.pieces.push(piece)
      line.advance += piece.width
      if (piece.kind === 'word') line.width = line.advance
      line.ascent = Math.max(line.ascent, piece.style.ascent)
      line.descent = Math.max(line.descent, piece.style.descent)
    }
    const next = () => {
      lines.push(line)
      line = this.#line()
    }
    for (const piece of this.#pieces) {
      if (piece.kind !== 'word') {
        add(piece)
        if (piece.kind === 'break') next()
        continue
      }
      if (line.width && line.advance + piece.width > width) next()
      if (piece.width <= width) {
        add(piece)
        continue
      }
      for (const part of split(piece.text)) {
        const measured = measure(piece.style, part).width
        if (line.width && line.advance + measured > width) next()
        add({ ...piece, text: part, width: measured })
      }
    }
    lines.push(line)
    const { maxLines, ellipsis, textAlign } = this.#style
    if (maxLines !== undefined && lines.length > maxLines) {
      lines.length = maxLines
      if (ellipsis) this.#ellipsize(lines[maxLines - 1]!, ellipsis, width)
    }
    let top = 0
    for (const each of lines) {
      if (!each.pieces.length) {
        each.ascent = this.#base.ascent
        each.descent = this.#base.descent
      }
      each.baseline = top + each.ascent
      top += each.ascent + each.descent
      const room = width - each.width
      each.left =
        textAlign === TextAlign.Center
          ? room / 2
          : textAlign === TextAlign.Right || textAlign === TextAlign.End
            ? room
            : 0
    }
    this.#lines = lines
  }

  #line(): Line {
    return {
      pieces: [],
      width: 0,
      advance: 0,
      ascent: 0,
      descent: 0,
      baseline: 0,
      left: 0,
    }
  }

  // trims the line's end until the ellipsis fits, in the last piece's style
  #ellipsize(line: Line, ellipsis: string, width: number) {
    const pieces = line.pieces.filter((piece) => piece.kind !== 'break')
    const style = pieces.at(-1)?.style ?? this.#base
    const mark: Piece = {
      text: ellipsis,
      style,
      width: measure(style, ellipsis).width,
      kind: 'word',
    }
    let advance = pieces.reduce((sum, piece) => sum + piece.width, 0)
    while (pieces.length && advance + mark.width > width) {
      const last = pieces.pop()!
      advance -= last.width
      if (last.kind !== 'word') continue
      // keeps the longest start of the word that fits
      const parts = split(last.text)
      for (let count = parts.length - 1; count > 0; count--) {
        const text = parts.slice(0, count).join('')
        const measured = measure(last.style, text).width
        if (advance + measured + mark.width <= width) {
          pieces.push({ ...last, text, width: measured })
          advance += measured
          break
        }
      }
    }
    while (pieces.at(-1)?.kind === 'space') advance -= pieces.pop()!.width
    pieces.push(mark)
    line.pieces = pieces
    line.advance = line.width = advance + mark.width
  }

  paint(context: DrawingContext, x: number, y: number) {
    const draw = (target: Context2D) => {
      target.textBaseline = 'alphabetic'
      target.textAlign = 'left'
      for (const line of this.#lines) {
        let at = x + line.left
        for (const piece of line.pieces) {
          if (piece.kind === 'word') {
            target.font = piece.style.font
            target.letterSpacing = piece.style.letterSpacing
            target.fillStyle = piece.style.color
            target.fillText(piece.text, at, y + line.baseline)
          }
          at += piece.width
        }
      }
    }
    if (context instanceof Canvas2DContext || context instanceof RecordingContext)
      context.paintWith(draw)
    else throw new Error('drawing needs a context from this drawing host')
  }

  getHeight() {
    const last = this.#lines.at(-1)
    return last ? last.baseline + last.descent : 0
  }
  getMaxWidth() {
    return this.#width
  }
  getLongestLine() {
    return Math.max(0, ...this.#lines.map((line) => line.width))
  }
  getMinIntrinsicWidth() {
    return Math.max(
      0,
      ...this.#pieces
        .filter((piece) => piece.kind === 'word')
        .map((piece) => piece.width),
    )
  }
  getMaxIntrinsicWidth() {
    let widest = 0
    let run = 0
    let content = 0
    for (const piece of this.#pieces) {
      if (piece.kind === 'break') {
        run = content = 0
        continue
      }
      run += piece.width
      if (piece.kind === 'word') content = run
      widest = Math.max(widest, content)
    }
    return widest
  }
  dispose() {}
}

export class WebParagraphBuilder implements ParagraphBuilder {
  #style: ParagraphStyle
  #stack: Style[]
  #pieces: Piece[] = []

  constructor(style: ParagraphStyle) {
    this.#style = style
    this.#stack = [resolve(style.textStyle)]
  }
  pushStyle(style: TextStyle) {
    this.#stack.push(resolve(style))
    return this
  }
  pop() {
    if (this.#stack.length > 1) this.#stack.pop()
    return this
  }
  addText(text: string) {
    const style = this.#stack.at(-1)!
    for (const [part] of text.matchAll(/\n|[^\S\n]+|\S+/g)) {
      const kind = part === '\n' ? 'break' : /\s/.test(part) ? 'space' : 'word'
      this.#pieces.push({
        text: part,
        style,
        width: kind === 'break' ? 0 : measure(style, part).width,
        kind,
      })
    }
    return this
  }
  build() {
    const paragraph = new WebParagraph(this.#pieces, this.#stack[0]!, this.#style)
    this.#pieces = []
    return paragraph
  }
  dispose() {}
}
