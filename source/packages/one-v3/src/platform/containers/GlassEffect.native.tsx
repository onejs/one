import { use } from 'react'
import { SkinContext } from '../../skin/context'
import { Skinned, type SkinnedState } from '../../skin/Skinned'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { glassEffects, glassEffectShapes } from '../generated/controlTypes'
import NativeGlass from '../specs/OneNativeGlassNativeComponent.native'
import type { CSSProperties } from '../../jsx'
import type { GlassEffectProps } from '../generated/containerTypes'
import type { StyleProp, ViewStyle } from 'react-native'

function flattenGlassStyle(input: StyleProp<ViewStyle>, into: CSSProperties) {
  if (!input || typeof input !== 'object') return
  if (Array.isArray(input)) {
    for (const item of input) flattenGlassStyle(item, into)
    return
  }
  for (const [key, value] of Object.entries(input)) {
    if (value !== undefined) Reflect.set(into, key, value)
  }
}

export function GlassEffect({
  glass = 'regular',
  interactive = false,
  shape,
  cornerRadius,
  tint,
  skin,
  skinState,
  children,
  style,
  swiftStyle,
  ...props
}: GlassEffectProps) {
  const activeSkin = use(SkinContext)
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  if (skinRole && activeSkin?.roles.has(skinRole)) {
    const merged: CSSProperties = { alignSelf: 'stretch' }
    const roleHasRadius = activeSkin.parts[skinRole]?.style?.borderRadius !== undefined
    if (cornerRadius !== undefined && !roleHasRadius)
      merged.borderRadius = shape === 'rectangle' ? 0 : cornerRadius
    flattenGlassStyle(style, merged)
    if (props.pointerEvents) Reflect.set(merged, 'pointerEvents', props.pointerEvents)
    const state: SkinnedState = {
      ...(interactive ? { interactive: true } : undefined),
      effect: glass,
      ...skinState,
    }
    return (
      <Skinned skin={skinRole} state={state} style={merged}>
        {children}
      </Skinned>
    )
  }
  if (!glassEffects.includes(glass))
    throw new Error(`iOS.GlassEffect glass must be one of ${glassEffects.join(', ')}`)
  if (shape !== undefined && !glassEffectShapes.includes(shape))
    throw new Error(
      `iOS.GlassEffect shape must be one of ${glassEffectShapes.join(', ')}`,
    )
  if (cornerRadius !== undefined && (!Number.isFinite(cornerRadius) || cornerRadius < 0))
    throw new Error('iOS.GlassEffect cornerRadius must be a non-negative number')
  if (shape !== undefined && shape !== 'roundedRectangle' && cornerRadius !== undefined)
    throw new Error('iOS.GlassEffect cornerRadius requires shape="roundedRectangle"')
  assertOneNativeChildren(children, 'iOS.GlassEffect')
  // the SDK's shapes; a radius alone rounds the default rectangle, as it clips the children
  const nativeShape =
    shape === 'rectangle' ||
    shape === 'roundedRectangle' ||
    (shape === undefined && cornerRadius !== undefined)
      ? 'rect'
      : shape === 'containerRelativeShape'
        ? 'containerRelative'
        : (shape ?? '')
  return (
    <NativeGlass
      {...props}
      {...swiftStyleProps({
        ...(cornerRadius !== undefined ? { cornerRadius } : {}),
        ...swiftStyle,
      })}
      style={[{ alignSelf: 'stretch' }, style]}
      glassEffect={glass}
      interactive={interactive}
      shape={nativeShape}
      cornerRadius={shape === 'rectangle' ? 0 : (cornerRadius ?? 0)}
      tint={tint}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGlass>
  )
}
