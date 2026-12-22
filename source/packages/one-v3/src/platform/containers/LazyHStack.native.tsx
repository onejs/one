import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { lazyHStackAlignments, type LazyHStackProps } from '../listTypes'
import NativeLazyHStack from '../specs/OneNativeLazyHStackNativeComponent.native'

export function LazyHStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyHStackProps) {
  if (!lazyHStackAlignments.includes(alignment))
    throw new Error(
      `iOS.LazyHStack alignment must be one of ${lazyHStackAlignments.join(', ')}`,
    )
  if (spacing !== undefined && (!Number.isFinite(spacing) || spacing < 0))
    throw new Error('iOS.LazyHStack spacing must be a non-negative number')
  assertOneNativeChildren(children, 'iOS.LazyHStack')
  return (
    <NativeLazyHStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      spacing={spacing ?? -1}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyHStack>
  )
}
