import { InsideContainer, swiftStyleProps, stackProps } from '../containerShared.native'
import { vStackAlignments, type VStackProps } from '../generated/containerTypes'
import NativeVStack from '../specs/OneNativeVStackNativeComponent.native'

export function VStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: VStackProps) {
  return (
    <NativeVStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      {...stackProps('iOS.VStack', vStackAlignments, alignment, spacing, children)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeVStack>
  )
}
