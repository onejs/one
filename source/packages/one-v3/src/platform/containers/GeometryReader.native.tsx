import { useRef, useState } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeGeometryReader from '../specs/OneNativeGeometryReaderNativeComponent.native'
import type { GeometryProxy, GeometryReaderProps } from '../groupTypes'

type GeometrySnapshot = {
  size: GeometryProxy['size']
  safeAreaInsets: GeometryProxy['safeAreaInsets']
  globalFrame: ReturnType<GeometryProxy['frame']>
  localFrame: ReturnType<GeometryProxy['frame']>
}

function geometryNumber(value: unknown): number | undefined {
  return typeof value === 'number' && Number.isFinite(value) ? value : undefined
}

function sameGeometry(a: GeometrySnapshot | null, b: GeometrySnapshot): boolean {
  if (!a) return false
  return (
    a.size.width === b.size.width &&
    a.size.height === b.size.height &&
    a.globalFrame.x === b.globalFrame.x &&
    a.globalFrame.y === b.globalFrame.y &&
    a.globalFrame.width === b.globalFrame.width &&
    a.globalFrame.height === b.globalFrame.height &&
    a.localFrame.x === b.localFrame.x &&
    a.localFrame.y === b.localFrame.y &&
    a.localFrame.width === b.localFrame.width &&
    a.localFrame.height === b.localFrame.height &&
    a.safeAreaInsets.top === b.safeAreaInsets.top &&
    a.safeAreaInsets.leading === b.safeAreaInsets.leading &&
    a.safeAreaInsets.bottom === b.safeAreaInsets.bottom &&
    a.safeAreaInsets.trailing === b.safeAreaInsets.trailing
  )
}

export function GeometryReader({
  children,
  style,
  swiftStyle,
  ...props
}: GeometryReaderProps) {
  const [geometry, setGeometry] = useState<GeometryProxy | null>(null)
  const latest = useRef<GeometrySnapshot | null>(null)
  if (typeof children !== 'function')
    throw new Error(
      'iOS.GeometryReader takes a render function of its geometry; pass (geometry) => content',
    )
  const content = geometry === null ? null : children(geometry)
  assertOneNativeChildren(content, 'iOS.GeometryReader')
  return (
    <NativeGeometryReader
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      onNativeGeometryReaderChange={({ nativeEvent: values }) => {
        const fields = [
          'x',
          'y',
          'width',
          'height',
          'localX',
          'localY',
          'localWidth',
          'localHeight',
          'sizeWidth',
          'sizeHeight',
          'safeAreaTop',
          'safeAreaLeading',
          'safeAreaBottom',
          'safeAreaTrailing',
        ] as const
        for (const field of fields) {
          if (geometryNumber(values?.[field]) === undefined)
            throw new Error('iOS.GeometryReader emitted an invalid geometry')
        }
        const next: GeometrySnapshot = {
          size: { width: values.sizeWidth, height: values.sizeHeight },
          safeAreaInsets: {
            top: values.safeAreaTop,
            leading: values.safeAreaLeading,
            bottom: values.safeAreaBottom,
            trailing: values.safeAreaTrailing,
          },
          globalFrame: {
            x: values.x,
            y: values.y,
            width: values.width,
            height: values.height,
          },
          localFrame: {
            x: values.localX,
            y: values.localY,
            width: values.localWidth,
            height: values.localHeight,
          },
        }
        if (sameGeometry(latest.current, next)) return
        latest.current = next
        setGeometry({
          size: next.size,
          safeAreaInsets: next.safeAreaInsets,
          frame(coordinateSpace) {
            if (coordinateSpace === 'global') return { ...next.globalFrame }
            if (coordinateSpace === 'local') return { ...next.localFrame }
            throw new Error(
              'Swift.GeometryProxy.frame supports global and local coordinate spaces; named spaces are not yet bound',
            )
          },
        })
      }}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeGeometryReader>
  )
}
