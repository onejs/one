import {
  BlendMode,
  PaintStyle,
  StrokeCap,
  StrokeJoin,
  type BlurStyle,
  type Color,
  type ColorInput,
  type Image,
  type MaskFilter,
  type Paint,
  type Point,
  type Shader,
} from './contract'

export type Context2D = CanvasRenderingContext2D | OffscreenCanvasRenderingContext2D

let probe: OffscreenCanvasRenderingContext2D | undefined

// Skia's Color: a css color, 0xAARRGGBB, or the channels themselves
export function parseColor(input: ColorInput): Color {
  if (input instanceof Float32Array) return input
  if (typeof input === 'number')
    return Float32Array.of(
      ((input >>> 16) & 255) / 255,
      ((input >>> 8) & 255) / 255,
      (input & 255) / 255,
      (input >>> 24) / 255,
    )
  // a server render makes module scope paints and never draws them
  if (typeof OffscreenCanvas === 'undefined') return Float32Array.of(0, 0, 0, 1)
  probe ??= new OffscreenCanvas(1, 1).getContext('2d', { willReadFrequently: true })!
  const resolve = (base: string) => {
    probe!.fillStyle = base
    probe!.fillStyle = input
    return probe!.fillStyle
  }
  const resolved = resolve('#000')
  if (resolved !== resolve('#fff')) throw new Error(`${input} is not a css color`)
  if (typeof resolved !== 'string') throw new Error(`${input} is not a css color`)
  const hex = /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(resolved)
  if (hex)
    return Float32Array.of(
      ...hex.slice(1).map((channel) => parseInt(channel, 16) / 255),
      1,
    )
  const rgba = /^rgba?\(([\d.]+), ([\d.]+), ([\d.]+)(?:, ([\d.]+))?\)$/.exec(resolved)
  if (rgba)
    return Float32Array.of(
      Number(rgba[1]) / 255,
      Number(rgba[2]) / 255,
      Number(rgba[3]) / 255,
      rgba[4] === undefined ? 1 : Number(rgba[4]),
    )
  // a wide-gamut color serializes as itself; the browser converts it on a pixel
  probe.clearRect(0, 0, 1, 1)
  probe.fillRect(0, 0, 1, 1)
  const [r, g, b, a] = probe.getImageData(0, 0, 1, 1).data
  return Float32Array.of(r! / 255, g! / 255, b! / 255, a! / 255)
}

export const cssColor = (color: Color) =>
  `rgba(${Math.round(color[0]! * 255)}, ${Math.round(color[1]! * 255)}, ${Math.round(color[2]! * 255)}, ${color[3]})`

const composites: Record<BlendMode, GlobalCompositeOperation> = {
  [BlendMode.Src]: 'copy',
  [BlendMode.SrcOver]: 'source-over',
  [BlendMode.DstOver]: 'destination-over',
  [BlendMode.SrcIn]: 'source-in',
  [BlendMode.DstIn]: 'destination-in',
  [BlendMode.SrcOut]: 'source-out',
  [BlendMode.DstOut]: 'destination-out',
  [BlendMode.SrcATop]: 'source-atop',
  [BlendMode.DstATop]: 'destination-atop',
  [BlendMode.Xor]: 'xor',
  [BlendMode.Plus]: 'lighter',
  [BlendMode.Screen]: 'screen',
  [BlendMode.Overlay]: 'overlay',
  [BlendMode.Darken]: 'darken',
  [BlendMode.Lighten]: 'lighten',
  [BlendMode.ColorDodge]: 'color-dodge',
  [BlendMode.ColorBurn]: 'color-burn',
  [BlendMode.HardLight]: 'hard-light',
  [BlendMode.SoftLight]: 'soft-light',
  [BlendMode.Difference]: 'difference',
  [BlendMode.Exclusion]: 'exclusion',
  [BlendMode.Multiply]: 'multiply',
  [BlendMode.Hue]: 'hue',
  [BlendMode.Saturation]: 'saturation',
  [BlendMode.Color]: 'color',
  [BlendMode.Luminosity]: 'luminosity',
}
const caps: Record<StrokeCap, CanvasLineCap> = {
  [StrokeCap.Butt]: 'butt',
  [StrokeCap.Round]: 'round',
  [StrokeCap.Square]: 'square',
}
const joins: Record<StrokeJoin, CanvasLineJoin> = {
  [StrokeJoin.Miter]: 'miter',
  [StrokeJoin.Round]: 'round',
  [StrokeJoin.Bevel]: 'bevel',
}

type Gradient =
  | { kind: 'linear'; start: Point; end: Point }
  | { kind: 'radial'; center: Point; radius: number }
  | { kind: 'sweep'; center: Point }

// a gradient made in the space it is drawn in, as Skia's shaders are
export class WebShader implements Shader {
  constructor(
    readonly gradient: Gradient,
    readonly colors: readonly Color[],
    readonly positions: readonly number[] | null,
  ) {
    if (colors.length < 2) throw new Error('a gradient needs at least two colors')
    if (positions && positions.length !== colors.length)
      throw new Error('a gradient needs one position per color')
  }
  style(context: Context2D) {
    const { gradient } = this
    const style =
      gradient.kind === 'linear'
        ? context.createLinearGradient(
            gradient.start.x,
            gradient.start.y,
            gradient.end.x,
            gradient.end.y,
          )
        : gradient.kind === 'radial'
          ? context.createRadialGradient(
              gradient.center.x,
              gradient.center.y,
              0,
              gradient.center.x,
              gradient.center.y,
              gradient.radius,
            )
          : context.createConicGradient(0, gradient.center.x, gradient.center.y)
    this.colors.forEach((color, index) =>
      style.addColorStop(
        this.positions?.[index] ?? index / (this.colors.length - 1),
        cssColor(color),
      ),
    )
    return style
  }
  dispose() {}
}

export class WebMaskFilter implements MaskFilter {
  constructor(
    readonly style: BlurStyle,
    readonly sigma: number,
    readonly respectCTM: boolean,
  ) {}
  dispose() {}
}

export class WebImage implements Image {
  constructor(readonly bitmap: ImageBitmap) {}
  width() {
    return this.bitmap.width
  }
  height() {
    return this.bitmap.height
  }
  dispose() {
    this.bitmap.close()
  }
}

export class WebPaint implements Paint {
  color = Float32Array.of(0, 0, 0, 1)
  style: PaintStyle = PaintStyle.Fill
  strokeWidth = 0
  cap: StrokeCap = StrokeCap.Butt
  join: StrokeJoin = StrokeJoin.Miter
  miter = 4
  blend: BlendMode = BlendMode.SrcOver
  shader: WebShader | null = null
  maskFilter: WebMaskFilter | null = null

  copy() {
    const paint = new WebPaint()
    Object.assign(paint, this, { color: this.color.slice() })
    return paint
  }
  reset() {
    Object.assign(this, new WebPaint())
  }
  setColor(color: Color) {
    this.color = color.slice()
  }
  setAlphaf(alpha: number) {
    this.color[3] = alpha
  }
  // canvas 2d always antialiases
  setAntiAlias() {}
  setStyle(style: PaintStyle) {
    this.style = style
  }
  setStrokeWidth(width: number) {
    this.strokeWidth = width
  }
  setStrokeCap(cap: StrokeCap) {
    this.cap = cap
  }
  setStrokeJoin(join: StrokeJoin) {
    this.join = join
  }
  setStrokeMiter(limit: number) {
    this.miter = limit
  }
  setBlendMode(mode: BlendMode) {
    this.blend = mode
  }
  setShader(shader: Shader | null) {
    if (shader !== null && !(shader instanceof WebShader))
      throw new Error('setShader needs a shader made by this drawing host')
    this.shader = shader
  }
  setMaskFilter(filter: MaskFilter | null) {
    if (filter !== null && !(filter instanceof WebMaskFilter))
      throw new Error('setMaskFilter needs a mask filter made by this drawing host')
    this.maskFilter = filter
  }
  dispose() {}

  // sets the context's state to draw with this paint; the caller saves and restores
  apply(context: Context2D) {
    const { a, b, c, d } = context.getTransform()
    const scale = Math.sqrt(Math.abs(a * d - b * c))
    context.globalCompositeOperation = composites[this.blend]
    if (this.maskFilter)
      context.filter = `blur(${this.maskFilter.sigma * (this.maskFilter.respectCTM ? scale : 1)}px)`
    let style: string | CanvasGradient = cssColor(this.color)
    if (this.shader) {
      style = this.shader.style(context)
      context.globalAlpha = this.color[3]!
    }
    context.fillStyle = style
    context.strokeStyle = style
    // a zero width is Skia's hairline, one device pixel wide
    context.lineWidth = this.strokeWidth || 1 / scale
    context.lineCap = caps[this.cap]
    context.lineJoin = joins[this.join]
    context.miterLimit = this.miter
  }
}

export function webPaint(paint: Paint) {
  if (!(paint instanceof WebPaint))
    throw new Error('drawing needs a paint made by this drawing host')
  return paint
}
