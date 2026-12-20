import { FillType, type Path, type PathBuilder, type Rect, type RRect } from './contract'

type Segment =
  | { op: 'M'; x: number; y: number }
  | { op: 'L'; x: number; y: number }
  | { op: 'Q'; x1: number; y1: number; x: number; y: number }
  | { op: 'C'; x1: number; y1: number; x2: number; y2: number; x: number; y: number }
  | { op: 'Z' }

// hit testing needs a context; any 2d context answers for a Path2D
let probe: OffscreenCanvasRenderingContext2D | undefined

export class WebPath implements Path {
  #path2d: Path2D | undefined
  constructor(
    readonly segments: readonly Segment[],
    readonly fill: FillType,
  ) {}
  get path2d() {
    return (this.#path2d ??= toPath2D(this.segments))
  }
  get rule(): CanvasFillRule {
    return this.fill === FillType.EvenOdd ? 'evenodd' : 'nonzero'
  }
  copy() {
    return new WebPath(this.segments, this.fill)
  }
  // like Skia's, the bounds include control points
  getBounds(): Rect {
    const xs: number[] = []
    const ys: number[] = []
    for (const segment of this.segments) {
      if (segment.op === 'Z') continue
      xs.push(segment.x)
      ys.push(segment.y)
      if (segment.op === 'Q' || segment.op === 'C') {
        xs.push(segment.x1)
        ys.push(segment.y1)
      }
      if (segment.op === 'C') {
        xs.push(segment.x2)
        ys.push(segment.y2)
      }
    }
    if (!xs.length) return { x: 0, y: 0, width: 0, height: 0 }
    const x = Math.min(...xs)
    const y = Math.min(...ys)
    return { x, y, width: Math.max(...xs) - x, height: Math.max(...ys) - y }
  }
  contains(x: number, y: number) {
    probe ??= new OffscreenCanvas(1, 1).getContext('2d')!
    return probe.isPointInPath(this.path2d, x, y, this.rule)
  }
  isEmpty() {
    return this.segments.length === 0
  }
  toSVGString() {
    return this.segments
      .map((segment) => {
        if (segment.op === 'Z') return 'Z'
        if (segment.op === 'Q')
          return `Q${segment.x1} ${segment.y1} ${segment.x} ${segment.y}`
        if (segment.op === 'C')
          return `C${segment.x1} ${segment.y1} ${segment.x2} ${segment.y2} ${segment.x} ${segment.y}`
        return `${segment.op}${segment.x} ${segment.y}`
      })
      .join('')
  }
  dispose() {}
}

function toPath2D(segments: readonly Segment[]) {
  const path = new Path2D()
  for (const segment of segments) {
    if (segment.op === 'M') path.moveTo(segment.x, segment.y)
    else if (segment.op === 'L') path.lineTo(segment.x, segment.y)
    else if (segment.op === 'Q')
      path.quadraticCurveTo(segment.x1, segment.y1, segment.x, segment.y)
    else if (segment.op === 'C')
      path.bezierCurveTo(
        segment.x1,
        segment.y1,
        segment.x2,
        segment.y2,
        segment.x,
        segment.y,
      )
    else path.closePath()
  }
  return path
}

const radians = (degrees: number) => (degrees * Math.PI) / 180

export class WebPathBuilder implements PathBuilder {
  #segments: Segment[] = []
  #fill: FillType = FillType.Winding
  // the current point and the start of the open contour
  #at: { x: number; y: number } | undefined
  #start = { x: 0, y: 0 }

  moveTo(x: number, y: number) {
    this.#segments.push({ op: 'M', x, y })
    this.#at = { x, y }
    this.#start = { x, y }
    return this
  }
  #ensureContour() {
    if (!this.#at) this.moveTo(this.#start.x, this.#start.y)
  }
  lineTo(x: number, y: number) {
    this.#ensureContour()
    this.#segments.push({ op: 'L', x, y })
    this.#at = { x, y }
    return this
  }
  quadTo(x1: number, y1: number, x: number, y: number) {
    this.#ensureContour()
    this.#segments.push({ op: 'Q', x1, y1, x, y })
    this.#at = { x, y }
    return this
  }
  cubicTo(x1: number, y1: number, x2: number, y2: number, x: number, y: number) {
    this.#ensureContour()
    this.#segments.push({ op: 'C', x1, y1, x2, y2, x, y })
    this.#at = { x, y }
    return this
  }
  close() {
    if (this.#at) this.#segments.push({ op: 'Z' })
    this.#at = undefined
    return this
  }
  // an elliptical arc in cubic pieces of at most 90 degrees; angles grow clockwise
  arcToOval(oval: Rect, startAngle: number, sweepAngle: number, forceMoveTo: boolean) {
    const rx = oval.width / 2
    const ry = oval.height / 2
    const cx = oval.x + rx
    const cy = oval.y + ry
    const point = (angle: number) => ({
      x: cx + rx * Math.cos(angle),
      y: cy + ry * Math.sin(angle),
    })
    let angle = radians(startAngle)
    const begin = point(angle)
    if (forceMoveTo || !this.#at) this.moveTo(begin.x, begin.y)
    else this.lineTo(begin.x, begin.y)
    const pieces = Math.max(1, Math.ceil(Math.abs(sweepAngle) / 90))
    const step = radians(sweepAngle) / pieces
    const k = (4 / 3) * Math.tan(step / 4)
    for (let piece = 0; piece < pieces; piece++) {
      const end = angle + step
      const from = point(angle)
      const to = point(end)
      this.cubicTo(
        from.x - k * rx * Math.sin(angle),
        from.y + k * ry * Math.cos(angle),
        to.x + k * rx * Math.sin(end),
        to.y - k * ry * Math.cos(end),
        to.x,
        to.y,
      )
      angle = end
    }
    return this
  }
  addRect(rect: Rect, isCCW = false) {
    const { x, y, width, height } = rect
    const corners = [
      [x + width, y],
      [x + width, y + height],
      [x, y + height],
    ]
    this.moveTo(x, y)
    for (const [px, py] of isCCW ? corners.reverse() : corners) this.lineTo(px!, py!)
    return this.close()
  }
  addOval(oval: Rect, isCCW = false) {
    this.arcToOval(oval, 0, isCCW ? -360 : 360, true)
    return this.close()
  }
  addCircle(x: number, y: number, r: number, isCCW = false) {
    return this.addOval({ x: x - r, y: y - r, width: r * 2, height: r * 2 }, isCCW)
  }
  addRRect(rrect: RRect, isCCW = false) {
    const { x, y, width, height } = rrect.rect
    const rx = Math.min(rrect.rx, width / 2)
    const ry = Math.min(rrect.ry, height / 2)
    if (rx <= 0 || ry <= 0) return this.addRect(rrect.rect, isCCW)
    const corner = (cx: number, cy: number, start: number) => ({
      x: cx - rx,
      y: cy - ry,
      width: rx * 2,
      height: ry * 2,
      start,
    })
    const corners = [
      corner(x + width - rx, y + ry, 270),
      corner(x + width - rx, y + height - ry, 0),
      corner(x + rx, y + height - ry, 90),
      corner(x + rx, y + ry, 180),
    ]
    if (isCCW) {
      this.moveTo(x + rx, y)
      for (const { start, ...oval } of corners.reverse())
        this.arcToOval(oval, start + 90, -90, false)
    } else {
      this.moveTo(x + width - rx, y)
      for (const { start, ...oval } of corners) this.arcToOval(oval, start, 90, false)
    }
    return this.close()
  }
  addPath(path: Path) {
    if (!(path instanceof WebPath))
      throw new Error('addPath needs a path made by this drawing host')
    for (const segment of path.segments) {
      if (segment.op === 'Z') this.close()
      else if (segment.op === 'M') this.moveTo(segment.x, segment.y)
      else if (segment.op === 'L') this.lineTo(segment.x, segment.y)
      else if (segment.op === 'Q')
        this.quadTo(segment.x1, segment.y1, segment.x, segment.y)
      else
        this.cubicTo(segment.x1, segment.y1, segment.x2, segment.y2, segment.x, segment.y)
    }
    return this
  }
  setFillType(fill: FillType) {
    this.#fill = fill
    return this
  }
  isEmpty() {
    return this.#segments.length === 0
  }
  build() {
    return new WebPath([...this.#segments], this.#fill)
  }
  dispose() {}
}

const argumentCounts: Record<string, number> = {
  m: 2,
  l: 2,
  h: 1,
  v: 1,
  c: 6,
  s: 4,
  q: 4,
  t: 2,
  a: 7,
  z: 0,
}

// svg path data, with relative commands, shorthand curves and arcs, or null when malformed
export function pathFromSVG(svg: string): WebPath | null {
  const tokens = svg.match(/[a-df-z]|[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi)
  if (!tokens || !/^[mM]$/.test(tokens[0]!))
    return svg.trim() ? null : new WebPath([], FillType.Winding)
  const builder = new WebPathBuilder()
  let x = 0
  let y = 0
  let startX = 0
  let startY = 0
  // the reflected control point for s and t
  let control: { x: number; y: number; op: 'C' | 'Q' } | undefined
  let index = 0
  let command = ''
  const read = () => {
    const value = Number(tokens[index++])
    if (!Number.isFinite(value)) throw new SyntaxError('expected a number')
    return value
  }
  // an arc flag is one character, so `a9 9 0 11-18 0` packs both flags into one token
  const flag = () => {
    const token = tokens[index]
    if (token?.[0] !== '0' && token?.[0] !== '1') throw new SyntaxError('expected a flag')
    if (token.length === 1) index++
    else tokens[index] = token.slice(1)
    return token[0] === '1'
  }
  try {
    while (index < tokens.length) {
      if (/[a-z]/i.test(tokens[index]!)) command = tokens[index++]!
      else if (!command || command === 'z' || command === 'Z') return null
      const lower = command.toLowerCase()
      const relative = command !== command.toUpperCase()
      const dx = relative ? x : 0
      const dy = relative ? y : 0
      // packed arc flags make fewer tokens than arguments; read and flag reject a short arc
      if (lower !== 'a' && index + argumentCounts[lower]! > tokens.length) return null
      if (lower === 'm') {
        x = read() + dx
        y = read() + dy
        builder.moveTo(x, y)
        startX = x
        startY = y
        command = relative ? 'l' : 'L'
        control = undefined
      } else if (lower === 'l' || lower === 'h' || lower === 'v') {
        if (lower !== 'v') x = read() + dx
        if (lower !== 'h') y = read() + dy
        builder.lineTo(x, y)
        control = undefined
      } else if (lower === 'c' || lower === 's') {
        const reflected = control?.op === 'C' ? control : undefined
        const x1 = lower === 'c' ? read() + dx : reflected ? 2 * x - reflected.x : x
        const y1 = lower === 'c' ? read() + dy : reflected ? 2 * y - reflected.y : y
        const x2 = read() + dx
        const y2 = read() + dy
        x = read() + dx
        y = read() + dy
        builder.cubicTo(x1, y1, x2, y2, x, y)
        control = { x: x2, y: y2, op: 'C' }
      } else if (lower === 'q' || lower === 't') {
        const reflected = control?.op === 'Q' ? control : undefined
        const x1 = lower === 'q' ? read() + dx : reflected ? 2 * x - reflected.x : x
        const y1 = lower === 'q' ? read() + dy : reflected ? 2 * y - reflected.y : y
        x = read() + dx
        y = read() + dy
        builder.quadTo(x1, y1, x, y)
        control = { x: x1, y: y1, op: 'Q' }
      } else if (lower === 'a') {
        const rx = Math.abs(read())
        const ry = Math.abs(read())
        const rotation = read()
        const large = flag()
        const sweep = flag()
        const toX = read() + dx
        const toY = read() + dy
        arcTo(builder, x, y, rx, ry, rotation, large, sweep, toX, toY)
        x = toX
        y = toY
        control = undefined
      } else {
        builder.close()
        x = startX
        y = startY
        control = undefined
      }
    }
  } catch (error) {
    if (error instanceof SyntaxError) return null
    throw error
  }
  return builder.build()
}

// svg's endpoint arc as cubics (svg 1.1 implementation notes, F.6.5 and F.6.6)
function arcTo(
  builder: WebPathBuilder,
  x0: number,
  y0: number,
  rx: number,
  ry: number,
  rotation: number,
  large: boolean,
  sweep: boolean,
  x: number,
  y: number,
) {
  if (rx === 0 || ry === 0 || (x0 === x && y0 === y)) {
    builder.lineTo(x, y)
    return
  }
  const phi = radians(rotation)
  const cos = Math.cos(phi)
  const sin = Math.sin(phi)
  const mx = (x0 - x) / 2
  const my = (y0 - y) / 2
  const x1 = cos * mx + sin * my
  const y1 = -sin * mx + cos * my
  const lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry)
  if (lambda > 1) {
    rx *= Math.sqrt(lambda)
    ry *= Math.sqrt(lambda)
  }
  const numerator = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
  const denominator = rx * rx * y1 * y1 + ry * ry * x1 * x1
  const factor =
    (large === sweep ? -1 : 1) * Math.sqrt(Math.max(0, numerator / denominator))
  const cx1 = (factor * rx * y1) / ry
  const cy1 = (-factor * ry * x1) / rx
  const cx = cos * cx1 - sin * cy1 + (x0 + x) / 2
  const cy = sin * cx1 + cos * cy1 + (y0 + y) / 2
  const angle = (ux: number, uy: number, vx: number, vy: number) =>
    Math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
  const start = angle(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry)
  let delta = angle((x1 - cx1) / rx, (y1 - cy1) / ry, (-x1 - cx1) / rx, (-y1 - cy1) / ry)
  if (!sweep && delta > 0) delta -= 2 * Math.PI
  if (sweep && delta < 0) delta += 2 * Math.PI
  const pieces = Math.max(1, Math.ceil(Math.abs(delta) / (Math.PI / 2)))
  const step = delta / pieces
  const k = (4 / 3) * Math.tan(step / 4)
  const map = (px: number, py: number) => ({
    x: cx + cos * px - sin * py,
    y: cy + sin * px + cos * py,
  })
  let theta = start
  for (let piece = 0; piece < pieces; piece++) {
    const next = theta + step
    const c1 = map(
      rx * (Math.cos(theta) - k * Math.sin(theta)),
      ry * (Math.sin(theta) + k * Math.cos(theta)),
    )
    const c2 = map(
      rx * (Math.cos(next) + k * Math.sin(next)),
      ry * (Math.sin(next) - k * Math.cos(next)),
    )
    const end =
      piece === pieces - 1 ? { x, y } : map(rx * Math.cos(next), ry * Math.sin(next))
    builder.cubicTo(c1.x, c1.y, c2.x, c2.y, end.x, end.y)
    theta = next
  }
}
