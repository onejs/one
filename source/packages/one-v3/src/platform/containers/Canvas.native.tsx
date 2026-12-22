import { useMemo, useState } from 'react'
import { canvasColorModes, type CanvasProps, type CanvasSize } from '../canvas'
import { recordCanvas } from '../canvasRecording.native'
import { swiftStyleProps } from '../containerShared.native'
import NativeCanvas from '../specs/OneNativeCanvasNativeComponent.native'

export function Canvas({
  children,
  opaque = false,
  colorMode = 'nonLinear',
  rendersAsynchronously = false,
  style,
  swiftStyle,
  ...props
}: CanvasProps) {
  const [size, setSize] = useState<CanvasSize | null>(null)
  const ops = useMemo(
    () =>
      size === null || typeof children !== 'function'
        ? '[]'
        : recordCanvas(children, size),
    [children, size],
  )
  if (typeof children !== 'function')
    throw new Error(
      'iOS.Canvas takes a render function of the context and size; pass (context, size) => void',
    )
  if (typeof opaque !== 'boolean' || typeof rendersAsynchronously !== 'boolean')
    throw new Error('iOS.Canvas opaque and rendersAsynchronously must be booleans')
  if (!canvasColorModes.includes(colorMode))
    throw new Error(`iOS.Canvas colorMode must be one of ${canvasColorModes.join(', ')}`)
  return (
    <NativeCanvas
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      ops={ops}
      opaque={opaque}
      colorMode={colorMode}
      rendersAsynchronously={rendersAsynchronously}
      onNativeCanvasSizeChange={({ nativeEvent }) => {
        const { width, height } = nativeEvent
        if (
          !Number.isFinite(width) ||
          !Number.isFinite(height) ||
          width < 0 ||
          height < 0
        )
          throw new Error('iOS.Canvas emitted an invalid size')
        setSize((current) =>
          current !== null && current.width === width && current.height === height
            ? current
            : { width, height },
        )
      }}
    />
  )
}

// SwiftUI's Table: native owns the headers and sort indicators and draws a cell by looking
// up the content React rendered for its row and column. place it where it can take a
// bounded height, as a List is.
