import { NativeView } from '@one/runtime/react-native/native-view'
import { Svg, Defs, LinearGradient, Rect, Stop } from '@one/runtime/vector/svg'
import { forwardRef, type ComponentProps } from 'react'
import type UpstreamGradient from '../../../one-v3/src/platform/specs/OneNativeLinearGradientNativeComponent.native'

function point(encoded: string) {
  const value: unknown = JSON.parse(encoded)
  if (
    typeof value !== 'object' ||
    value === null ||
    !('x' in value) ||
    !('y' in value) ||
    typeof value.x !== 'number' ||
    typeof value.y !== 'number' ||
    !Number.isFinite(value.x) ||
    !Number.isFinite(value.y)
  )
    throw new Error('linear gradient points require finite x and y coordinates')
  return { x: value.x, y: value.y }
}

export const NativeLinearGradient = forwardRef<
  unknown,
  ComponentProps<typeof UpstreamGradient>
>(function NativeLinearGradient(
  {
    colors,
    locations,
    startPoint,
    endPoint,
    swiftStyle,
    onNativeSDKEvent,
    children,
    ...props
  },
  ref,
) {
  if (swiftStyle && Object.keys(swiftStyle).length)
    throw new Error('core linear gradients do not support SwiftUI modifiers')
  const stops: unknown = JSON.parse(locations)
  if (
    !Array.isArray(stops) ||
    !stops.every(
      (value): value is number => typeof value === 'number' && Number.isFinite(value),
    ) ||
    (stops.length &&
      (stops.length !== colors.length ||
        stops.some(
          (value, index) =>
            value < 0 || value > 1 || (index > 0 && value < stops[index - 1]),
        )))
  )
    throw new Error(
      'linear gradient stops must match colors and be ordered between zero and one',
    )
  const start = point(startPoint),
    end = point(endPoint)
  return (
    <NativeView {...props} ref={ref}>
      <Svg
        viewBox="0 0 1 1"
        preserveAspectRatio="none"
        pointerEvents="none"
        style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0 }}
      >
        {colors.length ? (
          <>
            <Defs>
              <LinearGradient
                id="gradient"
                x1={start.x}
                y1={start.y}
                x2={end.x}
                y2={end.y}
              >
                {colors.map((color, index) => (
                  <Stop
                    key={index}
                    stopColor={color}
                    offset={
                      stops[index] ??
                      (colors.length > 1 ? index / (colors.length - 1) : 0)
                    }
                  />
                ))}
              </LinearGradient>
            </Defs>
            <Rect width={1} height={1} fill="url(#gradient)" />
          </>
        ) : null}
      </Svg>
      {children}
    </NativeView>
  )
})
