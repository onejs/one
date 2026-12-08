import {
  angle,
  blendModes,
  canvasFontWeights,
  finite,
  lineCaps,
  lineJoins,
  Path,
  point,
  rect,
  type BlendMode,
  type CanvasPoint,
  type CanvasSize,
  type FillStyle,
  type Gradient,
  type GraphicsContext,
  type PathElement,
  type Shading,
  type StrokeStyle,
} from './canvas'
import { unitPoints, type UnitPoint } from './listTypes'
import { processSwiftColor } from './swiftUIRuntime.native'
import type { ColorValue } from '../style/nativeStyleTypes'

type CanvasOperation = Record<string, unknown>

function nativeColor(owner: string, color: ColorValue): number {
  const processed = processSwiftColor(color)
  if (typeof processed !== 'number')
    throw new Error(`Swift.${owner} must be a color string or number`)
  return processed
}

function nativeGradient(owner: string, gradient: Gradient) {
  if (
    gradient === null ||
    typeof gradient !== 'object' ||
    !Array.isArray(gradient.stops) ||
    gradient.stops.length === 0
  )
    throw new Error(`Swift.${owner} needs a Gradient with at least one stop`)
  return gradient.stops.map((stop, index) => {
    const location = finite(`${owner} stop ${index} location`, stop.location)
    if (location < 0 || location > 1)
      throw new Error(`Swift.${owner} stop ${index} location must be between 0 and 1`)
    return { color: nativeColor(`${owner} stop ${index} color`, stop.color), location }
  })
}

function nativeShading(owner: string, shading: Shading) {
  if (shading === null || typeof shading !== 'object')
    throw new Error(`Swift.${owner} needs a Shading, such as Shading.color(...)`)
  if (shading.kind === 'color')
    return { kind: 'color', color: nativeColor(`${owner} color`, shading.color) }
  if (shading.kind === 'linearGradient')
    return {
      kind: 'linearGradient',
      stops: nativeGradient(owner, shading.gradient),
      start: point(`${owner} startPoint`, shading.startPoint),
      end: point(`${owner} endPoint`, shading.endPoint),
    }
  if (shading.kind === 'radialGradient') {
    const startRadius = finite(`${owner} startRadius`, shading.startRadius)
    const endRadius = finite(`${owner} endRadius`, shading.endRadius)
    if (startRadius < 0 || endRadius < 0)
      throw new Error(`Swift.${owner} radii must be zero or more`)
    return {
      kind: 'radialGradient',
      stops: nativeGradient(owner, shading.gradient),
      center: point(`${owner} center`, shading.center),
      startRadius,
      endRadius,
    }
  }
  if (shading.kind === 'conicGradient')
    return {
      kind: 'conicGradient',
      stops: nativeGradient(owner, shading.gradient),
      center: point(`${owner} center`, shading.center),
      angle: angle(`${owner} angle`, shading.angle),
    }
  throw new Error(`Swift.${owner} has an unknown shading`)
}

function nativeFillStyle(owner: string, style: FillStyle | undefined) {
  const eoFill = style?.eoFill ?? false
  const antialiased = style?.antialiased ?? true
  if (typeof eoFill !== 'boolean' || typeof antialiased !== 'boolean')
    throw new Error(`Swift.${owner} style eoFill and antialiased must be booleans`)
  return { eoFill, antialiased }
}

function nativeStrokeStyle(owner: string, style: number | StrokeStyle | undefined) {
  const input: StrokeStyle =
    typeof style === 'number' ? { lineWidth: style } : (style ?? {})
  const lineWidth =
    input.lineWidth === undefined ? 1 : finite(`${owner} lineWidth`, input.lineWidth)
  if (lineWidth < 0) throw new Error(`Swift.${owner} lineWidth must be zero or more`)
  const lineCap = input.lineCap ?? 'butt'
  if (!lineCaps.includes(lineCap))
    throw new Error(`Swift.${owner} lineCap must be one of ${lineCaps.join(', ')}`)
  const lineJoin = input.lineJoin ?? 'miter'
  if (!lineJoins.includes(lineJoin))
    throw new Error(`Swift.${owner} lineJoin must be one of ${lineJoins.join(', ')}`)
  const miterLimit =
    input.miterLimit === undefined ? 10 : finite(`${owner} miterLimit`, input.miterLimit)
  const dash = input.dash ?? []
  if (!Array.isArray(dash))
    throw new Error(`Swift.${owner} dash must be an array of lengths`)
  for (const length of dash) {
    if (finite(`${owner} dash length`, length) < 0)
      throw new Error(`Swift.${owner} dash lengths must be zero or more`)
  }
  const dashPhase =
    input.dashPhase === undefined ? 0 : finite(`${owner} dashPhase`, input.dashPhase)
  return { lineWidth, lineCap, lineJoin, miterLimit, dash: [...dash], dashPhase }
}

function nativeUnitPoint(owner: string, anchor: UnitPoint): CanvasPoint {
  if (typeof anchor === 'string') {
    if (!Object.hasOwn(unitPoints, anchor))
      throw new Error(`Swift.${owner} anchor ${anchor} is not a UnitPoint`)
    return { ...unitPoints[anchor] }
  }
  return point(`${owner} anchor`, anchor)
}

function nativePath(owner: string, path: Path): PathElement[] {
  if (!(path instanceof Path)) throw new Error(`Swift.${owner} needs a Path`)
  return path.elements
}

function recordingContext(ops: CanvasOperation[]): GraphicsContext {
  let opacity = 1
  let blendMode: BlendMode = 'normal'
  const context: GraphicsContext = {
    fill(path, shading, style) {
      ops.push({
        op: 'fill',
        path: nativePath('GraphicsContext.fill', path),
        shading: nativeShading('GraphicsContext.fill shading', shading),
        style: nativeFillStyle('GraphicsContext.fill', style),
      })
    },
    stroke(path, shading, style) {
      ops.push({
        op: 'stroke',
        path: nativePath('GraphicsContext.stroke', path),
        shading: nativeShading('GraphicsContext.stroke shading', shading),
        style: nativeStrokeStyle('GraphicsContext.stroke', style),
      })
    },
    draw(item, placement) {
      const owner = 'GraphicsContext.draw'
      let nativeItem: Record<string, unknown>
      if (item !== null && typeof item === 'object' && 'text' in item) {
        if (typeof item.text !== 'string')
          throw new Error(`Swift.${owner} text must be a string`)
        if (
          item.fontSize !== undefined &&
          finite(`${owner} fontSize`, item.fontSize) <= 0
        )
          throw new Error(`Swift.${owner} fontSize must be more than zero`)
        if (item.fontWeight !== undefined && !canvasFontWeights.includes(item.fontWeight))
          throw new Error(
            `Swift.${owner} fontWeight must be one of ${canvasFontWeights.join(', ')}`,
          )
        nativeItem = {
          kind: 'text',
          text: item.text,
          fontSize: item.fontSize ?? -1,
          fontWeight: item.fontWeight ?? 'regular',
          ...(item.color === undefined
            ? {}
            : { color: nativeColor(`${owner} color`, item.color) }),
        }
      } else if (item !== null && typeof item === 'object' && 'systemName' in item) {
        if (typeof item.systemName !== 'string' || !item.systemName)
          throw new Error(`Swift.${owner} systemName must be an SF Symbol name`)
        nativeItem = {
          kind: 'symbol',
          systemName: item.systemName,
          ...(item.color === undefined
            ? {}
            : { color: nativeColor(`${owner} color`, item.color) }),
        }
      } else
        throw new Error(`Swift.${owner} draws text { text } or a symbol { systemName }`)
      if (placement === null || typeof placement !== 'object')
        throw new Error(`Swift.${owner} needs { at, anchor? } or { in }`)
      if ('in' in placement) {
        ops.push({ op: 'draw', item: nativeItem, in: rect(`${owner} in`, placement.in) })
      } else if ('at' in placement) {
        ops.push({
          op: 'draw',
          item: nativeItem,
          at: point(`${owner} at`, placement.at),
          anchor: nativeUnitPoint(owner, placement.anchor ?? 'center'),
        })
      } else throw new Error(`Swift.${owner} needs { at, anchor? } or { in }`)
    },
    clip(path, style) {
      ops.push({
        op: 'clip',
        path: nativePath('GraphicsContext.clip', path),
        style: nativeFillStyle('GraphicsContext.clip', style),
      })
    },
    translateBy(x, y) {
      ops.push({
        op: 'translate',
        x: finite('GraphicsContext.translateBy x', x),
        y: finite('GraphicsContext.translateBy y', y),
      })
    },
    scaleBy(x, y) {
      ops.push({
        op: 'scale',
        x: finite('GraphicsContext.scaleBy x', x),
        y: finite('GraphicsContext.scaleBy y', y),
      })
    },
    rotate(by) {
      ops.push({ op: 'rotate', radians: angle('GraphicsContext.rotate by', by) })
    },
    get opacity() {
      return opacity
    },
    set opacity(value: number) {
      const next = finite('GraphicsContext.opacity', value)
      if (next < 0 || next > 1)
        throw new Error('Swift.GraphicsContext.opacity must be between 0 and 1')
      opacity = next
      ops.push({ op: 'opacity', value: next })
    },
    get blendMode() {
      return blendMode
    },
    set blendMode(value: BlendMode) {
      if (!blendModes.includes(value))
        throw new Error(
          `Swift.GraphicsContext.blendMode must be one of ${blendModes.join(', ')}`,
        )
      blendMode = value
      ops.push({ op: 'blendMode', mode: value })
    },
    drawLayer(draw) {
      if (typeof draw !== 'function')
        throw new Error(
          'Swift.GraphicsContext.drawLayer takes a function of the layer context',
        )
      const layerOps: CanvasOperation[] = []
      const layer = recordingContext(layerOps)
      // the layer starts from the state the context has, as SwiftUI's copy does.
      layer.opacity = opacity
      layer.blendMode = blendMode
      layerOps.length = 0
      draw(layer)
      ops.push({ op: 'layer', ops: layerOps })
    },
  }
  return context
}

// the operations the closure recorded for a canvas of this size, as native's JSON.
export function recordCanvas(
  draw: (context: GraphicsContext, size: CanvasSize) => void,
  size: CanvasSize,
): string {
  const ops: CanvasOperation[] = []
  draw(recordingContext(ops), size)
  return JSON.stringify(ops)
}
