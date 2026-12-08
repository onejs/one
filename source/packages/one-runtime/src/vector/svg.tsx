import { Vector, type PeachInstance } from '@one/runtime/web/react-client'
import {
  Children,
  createContext,
  createElement,
  forwardRef,
  useContext,
  useState,
  type ReactNode,
  type Ref,
} from 'react'
import useColorScheme from 'react-native/Libraries/Utilities/useColorScheme'
import { svgContent } from './svg-content.native'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { NativeStyle } from '@one/runtime/core/style/schema-source'
import type { SvgAttributes, SvgKind } from '@one/runtime/core/vector/svgContentContract'

export type SvgProps = {
  width?: number | string
  height?: number | string
  viewBox?: string
  preserveAspectRatio?: string
  pointerEvents?: 'auto' | 'none' | 'box-none' | 'box-only'
  style?: StyleProp<NativeStyle>
  testID?: string
  accessibilityLabel?: string
  color?: unknown
  fill?: unknown
  stroke?: unknown
  strokeWidth?: number | string
  strokeLinecap?: string
  strokeLinejoin?: string
  strokeMiterlimit?: number | string
  strokeDasharray?: string | number[]
  strokeDashoffset?: number | string
  fillRule?: string
  clipRule?: string
  visibility?: string
  fillOpacity?: number | string
  strokeOpacity?: number | string
  opacity?: number | string
  children?: ReactNode
}
type SvgShapeProps = SvgAttributes & { children?: ReactNode }
const shape = (kind: SvgKind) => (props: SvgShapeProps) =>
  createElement('peach-svg-shape', { svgShape: { kind, props } }, props.children)
export const Path = shape('path'),
  Circle = shape('circle'),
  Rect = shape('rect'),
  G = shape('g'),
  Line = shape('line'),
  Polyline = shape('polyline'),
  Polygon = shape('polygon'),
  Ellipse = shape('ellipse'),
  Defs = shape('defs'),
  LinearGradient = shape('linearGradient'),
  Stop = shape('stop'),
  Image = shape('image'),
  Mask = shape('mask'),
  ClipPath = shape('clipPath'),
  Use = shape('use')
export function RadialGradient(): never {
  throw new Error('radial gradients are not part of the core SVG adapter')
}
export function Text({ children, ...props }: SvgShapeProps) {
  const parts = Children.toArray(children)
  if (parts.some((part) => typeof part !== 'string' && typeof part !== 'number'))
    throw new Error('SVG text requires inline text children')
  return createElement('peach-svg-shape', {
    svgShape: { kind: 'text', props: { ...props, value: parts.join('') } },
  })
}

const SvgRoot = forwardRef<PeachInstance, SvgProps>(function SvgRoot(props, ref) {
  const dark = useColorScheme() === 'dark'
  const [size, setSize] = useState({ width: 0, height: 0 })
  const width =
    typeof props.width === 'number' ? props.width : Number(props.width) || size.width
  const height =
    typeof props.height === 'number' ? props.height : Number(props.height) || size.height
  return (
    <Vector
      ref={ref}
      rnStyle={[
        {
          width:
            props.width == null
              ? '100%'
              : Number.isFinite(Number(props.width))
                ? Number(props.width)
                : props.width,
          height:
            props.height == null
              ? '100%'
              : Number.isFinite(Number(props.height))
                ? Number(props.height)
                : props.height,
          flexShrink: 0,
          pointerEvents: props.pointerEvents,
        },
        props.style,
      ]}
      svgRoot={(nodes) => svgContent({ props, width, height, dark }, nodes)}
      onFrame={(event) => {
        const { width, height } = event.frame
        setSize((previous) =>
          previous.width === width && previous.height === height
            ? previous
            : { width, height },
        )
      }}
      accessibility={
        typeof props.testID === 'string' || typeof props.accessibilityLabel === 'string'
          ? {
              identifier: typeof props.testID === 'string' ? props.testID : undefined,
              label:
                typeof props.accessibilityLabel === 'string'
                  ? props.accessibilityLabel
                  : undefined,
            }
          : undefined
      }
    >
      {props.children}
    </Vector>
  )
})
const InsideSvg = createContext(false)
const NestedSvg = (props: {
  ref?: Ref<PeachInstance>
  svgShape: { kind: 'svg'; props: SvgProps }
  children?: ReactNode
}) => createElement('peach-svg-shape', props)

export const Svg = forwardRef<PeachInstance, SvgProps>(function Svg(props, ref) {
  if (useContext(InsideSvg))
    return (
      <NestedSvg ref={ref} svgShape={{ kind: 'svg', props }}>
        {props.children}
      </NestedSvg>
    )
  return (
    <InsideSvg.Provider value={true}>
      <SvgRoot {...props} ref={ref} />
    </InsideSvg.Provider>
  )
})
export default Svg
