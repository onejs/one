import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { lazyVStackAlignments, type LazyVStackProps } from '../listTypes'
import NativeLazyVStack from '../specs/OneNativeLazyVStackNativeComponent.native'

export function LazyVStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyVStackProps) {
  if (!lazyVStackAlignments.includes(alignment))
    throw new Error(
      `iOS.LazyVStack alignment must be one of ${lazyVStackAlignments.join(', ')}`,
    )
  if (spacing !== undefined && (!Number.isFinite(spacing) || spacing < 0))
    throw new Error('iOS.LazyVStack spacing must be a non-negative number')
  assertOneNativeChildren(children, 'iOS.LazyVStack')
  return (
    <NativeLazyVStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      spacing={spacing ?? -1}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyVStack>
  )
}
