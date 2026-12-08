import type { Matrix } from './recordContract'

type Box = readonly [number, number, number, number]
type Root = readonly [...Box, ...Box]
export interface SvgViewBoxTransform {
  translateX: number
  translateY: number
  scaleX: number
  scaleY: number
}

declare global {
  function __peachValue(
    op: 'svgGeometry',
    cmd: 'aspect',
    value: unknown,
  ): readonly [number, number]
  function __peachValue(
    op: 'svgGeometry',
    cmd: 'transform',
    value: unknown,
    strict: number,
  ): Matrix | string | undefined
  function __peachValue(
    op: 'svgGeometry',
    cmd: 'fit',
    aspect: unknown,
    vw: number,
    vh: number,
    x: number,
    y: number,
    width: number,
    height: number,
  ): Box
  function __peachValue(
    op: 'svgGeometry',
    cmd: 'root',
    props: Record<string, unknown>,
    vw: number,
    vh: number,
  ): Root
}

export function normalizeTransformZero(value: number) {
  return value === 0 ? 0 : value
}

export function svgAspectRatio(value: unknown) {
  return __peachValue('svgGeometry', 'aspect', value)
}

export function svgTransform(value: unknown): Matrix
export function svgTransform(value: unknown, attribute: true): Matrix | undefined
export function svgTransform(value: unknown, attribute = false): Matrix | undefined {
  const result = __peachValue('svgGeometry', 'transform', value, Number(attribute))
  if (typeof result === 'string') throw new Error(result)
  return result
}

export function resolveSvgViewBoxTransform(
  viewportWidth: number,
  viewportHeight: number,
  viewBoxX: number,
  viewBoxY: number,
  viewBoxWidth: number,
  viewBoxHeight: number,
  preserveAspectRatio: unknown,
): SvgViewBoxTransform {
  const [translateX, translateY, scaleX, scaleY] = __peachValue(
    'svgGeometry',
    'fit',
    preserveAspectRatio,
    viewportWidth,
    viewportHeight,
    viewBoxX,
    viewBoxY,
    viewBoxWidth,
    viewBoxHeight,
  )
  return { translateX, translateY, scaleX, scaleY }
}

export function resolveSvgRootViewBoxTransform(
  props: Record<string, unknown>,
  viewportWidth: number,
  viewportHeight: number,
) {
  const [
    translateX,
    translateY,
    scaleX,
    scaleY,
    viewBoxX,
    viewBoxY,
    viewBoxWidth,
    viewBoxHeight,
  ] = __peachValue('svgGeometry', 'root', props, viewportWidth, viewportHeight)
  return {
    translateX,
    translateY,
    scaleX,
    scaleY,
    viewBoxX,
    viewBoxY,
    viewBoxWidth,
    viewBoxHeight,
  }
}
