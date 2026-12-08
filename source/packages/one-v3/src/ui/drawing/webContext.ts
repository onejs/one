import {
  ClipOp,
  FilterMode,
  MipmapMode,
  PaintStyle,
  type Color,
  type DrawingContext,
  type Image,
  type Paint,
  type Path,
  type Picture,
  type PictureRecorder,
  type Rect,
  type RRect,
} from './contract'
import { cssColor, webPaint, WebImage, WebPaint, type Context2D } from './webPaint'
import { WebPath, WebPathBuilder } from './webPath'

// a rect larger than any canvas, in whatever space is current
const everywhere = { x: -1e7, y: -1e7, width: 2e7, height: 2e7 }

const shape = (build: (builder: WebPathBuilder) => unknown) => {
  const builder = new WebPathBuilder()
  build(builder)
  return builder.build()
}

function webPath(path: Path) {
  if (!(path instanceof WebPath))
    throw new Error('drawing needs a path made by this drawing host')
  return path
}
function webImage(image: Image) {
  if (!(image instanceof WebImage))
    throw new Error('drawing needs an image made by this drawing host')
  return image
}
function webPicture(picture: Picture) {
  if (!(picture instanceof WebPicture))
    throw new Error('drawing needs a picture made by this drawing host')
  return picture
}

type Layer = { context: Context2D; paint: WebPaint | null; parent: Context2D }

// Skia's canvas on a canvas 2d context. a layer draws into its own canvas and
// composites with its paint's alpha and blend mode on restore.
export class Canvas2DContext implements DrawingContext {
  #context: Context2D
  #stack: (Layer | null)[] = []

  constructor(context: Context2D) {
    this.#context = context
  }

  save() {
    this.#context.save()
    this.#stack.push(null)
    return this.#stack.length
  }
  saveLayer(paint?: Paint | null, bounds?: Rect | null) {
    const parent = this.#context
    parent.save()
    const context = new OffscreenCanvas(
      parent.canvas.width,
      parent.canvas.height,
    ).getContext('2d')!
    context.setTransform(parent.getTransform())
    if (bounds) {
      context.beginPath()
      context.rect(bounds.x, bounds.y, bounds.width, bounds.height)
      context.clip()
    }
    this.#stack.push({ context, paint: paint ? webPaint(paint) : null, parent })
    this.#context = context
    return this.#stack.length
  }
  restore() {
    if (!this.#stack.length) return
    const layer = this.#stack.pop()
    if (!layer) {
      this.#context.restore()
      return
    }
    const { parent, paint, context } = layer
    parent.setTransform(1, 0, 0, 1, 0, 0)
    if (paint) {
      paint.apply(parent)
      parent.globalAlpha = paint.color[3]!
    }
    parent.drawImage(context.canvas, 0, 0)
    parent.restore()
    this.#context = parent
  }
  restoreToCount(count: number) {
    while (this.#stack.length >= count && this.#stack.length) this.restore()
  }
  // ends a frame with every save restored, as Skia does when a recording ends
  finish() {
    this.restoreToCount(1)
  }

  translate(dx: number, dy: number) {
    this.#context.translate(dx, dy)
  }
  scale(sx: number, sy: number) {
    this.#context.scale(sx, sy)
  }
  rotate(degrees: number, rx: number, ry: number) {
    this.#context.translate(rx, ry)
    this.#context.rotate((degrees * Math.PI) / 180)
    this.#context.translate(-rx, -ry)
  }

  // difference clips keep what lies outside the shape: the shape inside a rect
  // larger than the canvas, filled even-odd
  #clip(path: WebPath, op: ClipOp) {
    if (op === ClipOp.Intersect) {
      this.#context.clip(path.path2d, path.rule)
      return
    }
    const outside = new Path2D(path.path2d)
    outside.rect(everywhere.x, everywhere.y, everywhere.width, everywhere.height)
    this.#context.clip(outside, 'evenodd')
  }
  clipRect(rect: Rect, op: ClipOp) {
    this.#clip(
      shape((builder) => builder.addRect(rect)),
      op,
    )
  }
  clipRRect(rrect: RRect, op: ClipOp) {
    this.#clip(
      shape((builder) => builder.addRRect(rrect)),
      op,
    )
  }
  clipPath(path: Path, op: ClipOp) {
    this.#clip(webPath(path), op)
  }

  #fill(color: Color, operation: GlobalCompositeOperation) {
    const context = this.#context
    context.save()
    context.globalCompositeOperation = operation
    context.fillStyle = cssColor(color)
    context.fillRect(everywhere.x, everywhere.y, everywhere.width, everywhere.height)
    context.restore()
  }
  clear(color: Color) {
    this.#fill(color, 'copy')
  }
  drawColor(color: Color) {
    this.#fill(color, 'source-over')
  }

  #draw(path: WebPath, paint: Paint, style?: PaintStyle) {
    const draw = webPaint(paint)
    const context = this.#context
    context.save()
    draw.apply(context)
    if ((style ?? draw.style) === PaintStyle.Stroke) context.stroke(path.path2d)
    else context.fill(path.path2d, path.rule)
    context.restore()
  }
  drawPaint(paint: Paint) {
    this.#draw(
      shape((builder) => builder.addRect(everywhere)),
      paint,
      PaintStyle.Fill,
    )
  }
  drawRect(rect: Rect, paint: Paint) {
    this.#draw(
      shape((builder) => builder.addRect(rect)),
      paint,
    )
  }
  drawRRect(rrect: RRect, paint: Paint) {
    this.#draw(
      shape((builder) => builder.addRRect(rrect)),
      paint,
    )
  }
  drawOval(oval: Rect, paint: Paint) {
    this.#draw(
      shape((builder) => builder.addOval(oval)),
      paint,
    )
  }
  drawCircle(cx: number, cy: number, radius: number, paint: Paint) {
    this.#draw(
      shape((builder) => builder.addCircle(cx, cy, radius)),
      paint,
    )
  }
  // Skia strokes a line whatever the paint's style
  drawLine(x0: number, y0: number, x1: number, y1: number, paint: Paint) {
    this.#draw(
      shape((builder) => builder.moveTo(x0, y0).lineTo(x1, y1)),
      paint,
      PaintStyle.Stroke,
    )
  }
  drawArc(
    oval: Rect,
    startAngle: number,
    sweepAngle: number,
    useCenter: boolean,
    paint: Paint,
  ) {
    const path = shape((builder) => {
      if (useCenter) builder.moveTo(oval.x + oval.width / 2, oval.y + oval.height / 2)
      builder.arcToOval(oval, startAngle, sweepAngle, !useCenter)
      if (useCenter) builder.close()
    })
    this.#draw(path, paint)
  }
  drawPath(path: Path, paint: Paint) {
    this.#draw(webPath(path), paint)
  }

  #image(
    image: Image,
    paint: Paint | null | undefined,
    smooth: boolean,
    place: (context: Context2D, bitmap: ImageBitmap) => void,
  ) {
    const context = this.#context
    context.save()
    if (paint) {
      const draw = webPaint(paint)
      draw.apply(context)
      context.globalAlpha = draw.color[3]!
    }
    context.imageSmoothingEnabled = smooth
    place(context, webImage(image).bitmap)
    context.restore()
  }
  drawImage(image: Image, x: number, y: number, paint?: Paint | null) {
    this.#image(image, paint, true, (context, bitmap) => context.drawImage(bitmap, x, y))
  }
  drawImageRect(image: Image, src: Rect, dest: Rect, paint: Paint) {
    this.drawImageRectOptions(image, src, dest, FilterMode.Linear, MipmapMode.None, paint)
  }
  drawImageRectOptions(
    image: Image,
    src: Rect,
    dest: Rect,
    filter: FilterMode,
    mipmap: MipmapMode,
    paint?: Paint | null,
  ) {
    this.#image(image, paint, filter === FilterMode.Linear, (context, bitmap) => {
      context.imageSmoothingQuality = mipmap === MipmapMode.Linear ? 'high' : 'low'
      context.drawImage(
        bitmap,
        src.x,
        src.y,
        src.width,
        src.height,
        dest.x,
        dest.y,
        dest.width,
        dest.height,
      )
    })
  }
  drawPicture(picture: Picture) {
    const count = this.save()
    webPicture(picture).playback(this)
    this.restoreToCount(count)
  }
  // draws with the 2d context in the current transform and clip, as text does
  paintWith(paint: (context: Context2D) => void) {
    const context = this.#context
    context.save()
    paint(context)
    context.restore()
  }
}

type Operation = (context: Canvas2DContext) => void

class WebPicture implements Picture {
  constructor(readonly operations: readonly Operation[]) {}
  playback(context: Canvas2DContext) {
    for (const operation of this.operations) operation(context)
  }
  dispose() {}
}

// records calls to replay later. a paint is copied when it is used, as Skia
// records a paint's value, so the caller may change or reset it afterwards.
export class RecordingContext implements DrawingContext {
  readonly operations: Operation[] = []
  #depth = 0

  #record(operation: Operation) {
    this.operations.push(operation)
  }
  save() {
    this.#record((context) => context.save())
    return ++this.#depth
  }
  saveLayer(paint?: Paint | null, bounds?: Rect | null) {
    const value = paint ? webPaint(paint).copy() : null
    this.#record((context) => context.saveLayer(value, bounds))
    return ++this.#depth
  }
  restore() {
    if (!this.#depth) return
    this.#depth--
    this.#record((context) => context.restore())
  }
  translate(dx: number, dy: number) {
    this.#record((context) => context.translate(dx, dy))
  }
  scale(sx: number, sy: number) {
    this.#record((context) => context.scale(sx, sy))
  }
  rotate(degrees: number, rx: number, ry: number) {
    this.#record((context) => context.rotate(degrees, rx, ry))
  }
  clipRect(rect: Rect, op: ClipOp) {
    this.#record((context) => context.clipRect(rect, op))
  }
  clipRRect(rrect: RRect, op: ClipOp) {
    this.#record((context) => context.clipRRect(rrect, op))
  }
  clipPath(path: Path, op: ClipOp) {
    this.#record((context) => context.clipPath(path, op))
  }
  clear(color: Color) {
    const value = color.slice()
    this.#record((context) => context.clear(value))
  }
  drawColor(color: Color) {
    const value = color.slice()
    this.#record((context) => context.drawColor(value))
  }
  drawPaint(paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawPaint(value))
  }
  drawRect(rect: Rect, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawRect(rect, value))
  }
  drawRRect(rrect: RRect, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawRRect(rrect, value))
  }
  drawOval(oval: Rect, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawOval(oval, value))
  }
  drawCircle(cx: number, cy: number, radius: number, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawCircle(cx, cy, radius, value))
  }
  drawLine(x0: number, y0: number, x1: number, y1: number, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawLine(x0, y0, x1, y1, value))
  }
  drawArc(
    oval: Rect,
    startAngle: number,
    sweepAngle: number,
    useCenter: boolean,
    paint: Paint,
  ) {
    const value = webPaint(paint).copy()
    this.#record((context) =>
      context.drawArc(oval, startAngle, sweepAngle, useCenter, value),
    )
  }
  drawPath(path: Path, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawPath(path, value))
  }
  drawImage(image: Image, x: number, y: number, paint?: Paint | null) {
    const value = paint ? webPaint(paint).copy() : null
    this.#record((context) => context.drawImage(image, x, y, value))
  }
  drawImageRect(image: Image, src: Rect, dest: Rect, paint: Paint) {
    const value = webPaint(paint).copy()
    this.#record((context) => context.drawImageRect(image, src, dest, value))
  }
  drawImageRectOptions(
    image: Image,
    src: Rect,
    dest: Rect,
    filter: FilterMode,
    mipmap: MipmapMode,
    paint?: Paint | null,
  ) {
    const value = paint ? webPaint(paint).copy() : null
    this.#record((context) =>
      context.drawImageRectOptions(image, src, dest, filter, mipmap, value),
    )
  }
  drawPicture(picture: Picture) {
    webPicture(picture)
    this.#record((context) => context.drawPicture(picture))
  }
  paintWith(paint: (context: Context2D) => void) {
    this.#record((context) => context.paintWith(paint))
  }
  // a recording ends with every save restored
  finish() {
    while (this.#depth) this.restore()
    return new WebPicture(this.operations)
  }
}

export class WebPictureRecorder implements PictureRecorder {
  #recording: RecordingContext | undefined
  beginRecording() {
    this.#recording = new RecordingContext()
    return this.#recording
  }
  finishRecordingAsPicture() {
    if (!this.#recording)
      throw new Error('finishRecordingAsPicture needs beginRecording first')
    const picture = this.#recording.finish()
    this.#recording = undefined
    return picture
  }
  dispose() {}
}
