import { InsideContainer, swiftStyleProps, stackProps } from '../containerShared.native'
import { hStackAlignments, type HStackProps } from '../generated/containerTypes'
import NativeHStack from '../specs/OneNativeHStackNativeComponent.native'

export function HStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: HStackProps) {
  return (
    <NativeHStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      {...stackProps('iOS.HStack', hStackAlignments, alignment, spacing, children)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeHStack>
  )
}
