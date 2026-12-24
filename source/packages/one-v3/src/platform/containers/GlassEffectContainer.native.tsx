import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeGlassEffectContainer from '../specs/OneNativeGlassEffectContainerNativeComponent.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'
import type { GlassEffectContainerProps } from '../groupTypes'

export function GlassEffectContainer({
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: GlassEffectContainerProps) {
  if (swiftSystemVersion() < 26)
    throw new Error('iOS.GlassEffectContainer requires iOS 26 or newer')
  if (spacing !== undefined && !Number.isFinite(spacing))
    throw new Error('iOS.GlassEffectContainer spacing must be finite')
  assertOneNativeChildren(children, 'iOS.GlassEffectContainer')
  return (
    <NativeGlassEffectContainer
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      spacing={spacing ?? 0}
      hasSpacing={spacing !== undefined}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGlassEffectContainer>
  )
}

// the content builder runs only after SwiftUI supplies real geometry. native
// transport keeps frames as data; the public proxy preserves the SDK method.
