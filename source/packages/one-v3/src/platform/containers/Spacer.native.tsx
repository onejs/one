import { useContext } from 'react'
import { InsideContainer, swiftStyleProps } from '../containerShared.native'
import NativeSpacer from '../specs/OneNativeSpacerNativeComponent.native'
import type { SpacerProps } from '../generated/containerTypes'

export function Spacer({ minLength = 0, style, swiftStyle, ...props }: SpacerProps) {
  const inside = useContext(InsideContainer)
  if (!Number.isFinite(minLength) || minLength < 0)
    throw new Error('iOS.Spacer minLength must be a non-negative number')
  return (
    <NativeSpacer
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={inside ? style : [{ minWidth: minLength, minHeight: minLength }, style]}
      minLength={minLength}
    />
  )
}
