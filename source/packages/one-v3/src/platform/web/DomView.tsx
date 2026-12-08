import { useEffect, useRef, type CSSProperties, type ReactNode } from 'react'
import { flattenStyle } from '../effects/normalize'
import { viewAttributes, type WebViewProps } from '../viewAttributes'
import type {
  LayoutChangeEvent,
  StyleProp,
  TextStyle,
  ViewStyle,
} from '../../style/nativeStyleTypes'

// one's web components render plain divs so no web bundle needs
// react-native-web. this is the box a react native View lays out as, so a
// View style means the same thing on every platform.
export const VIEW_BASE: CSSProperties = {
  display: 'flex',
  flexDirection: 'column',
  flexShrink: 0,
  position: 'relative',
  boxSizing: 'border-box',
  minWidth: 0,
  minHeight: 0,
}

function cssLength(value: unknown): value is string | number {
  return typeof value === 'string' || typeof value === 'number'
}

// a View style is layout css: react-dom adds px to its bare numbers. only the
// axis shorthands react native adds on top of css need expanding.
export function domStyle(style: StyleProp<ViewStyle | TextStyle>): CSSProperties {
  const {
    paddingHorizontal,
    paddingVertical,
    marginHorizontal,
    marginVertical,
    ...rest
  } = flattenStyle(style)
  return {
    ...(cssLength(paddingHorizontal) && {
      paddingLeft: paddingHorizontal,
      paddingRight: paddingHorizontal,
    }),
    ...(cssLength(paddingVertical) && {
      paddingTop: paddingVertical,
      paddingBottom: paddingVertical,
    }),
    ...(cssLength(marginHorizontal) && {
      marginLeft: marginHorizontal,
      marginRight: marginHorizontal,
    }),
    ...(cssLength(marginVertical) && {
      marginTop: marginVertical,
      marginBottom: marginVertical,
    }),
    ...rest,
  }
}

export type DomViewProps = WebViewProps & {
  children?: ReactNode
  baseStyle?: CSSProperties
}

// a View for one's own web components: style, test id, native id, label and
// onLayout, the props they pass through.
export function DomView({
  onLayout,
  style,
  baseStyle,
  children,
  ...props
}: DomViewProps) {
  const ref = useRef<HTMLDivElement>(null)
  const onLayoutRef = useRef(onLayout)
  useEffect(() => {
    onLayoutRef.current = onLayout
  }, [onLayout])
  const observesLayout = onLayout != null

  useEffect(() => {
    const node = ref.current
    if (!observesLayout || !node) return
    const observer = new ResizeObserver(() => {
      const layout = {
        x: node.offsetLeft,
        y: node.offsetTop,
        width: node.offsetWidth,
        height: node.offsetHeight,
      }
      const listener = onLayoutRef.current
      if (!listener) return
      // web layout callbacks receive the measurements without a native event target.
      const event: Pick<LayoutChangeEvent, 'nativeEvent' | 'timeStamp'> = {
        nativeEvent: { layout },
        timeStamp: Date.now(),
      }
      Reflect.apply(listener, undefined, [event])
    })
    observer.observe(node)
    return () => observer.disconnect()
  }, [observesLayout])

  return (
    <div
      ref={ref}
      {...viewAttributes(props)}
      style={{
        ...VIEW_BASE,
        ...baseStyle,
        ...domStyle(style),
      }}
    >
      {children}
    </div>
  )
}
