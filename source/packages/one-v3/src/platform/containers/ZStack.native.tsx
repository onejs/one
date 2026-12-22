import {
  InsideContainer,
  assertOneNativeChildren,
  assertNoGreedyContainer,
  swiftStyleProps,
} from '../containerShared.native'
import { zStackAlignments, type ZStackProps } from '../generated/containerTypes'
import NativeZStack from '../specs/OneNativeZStackNativeComponent.native'

export function ZStack({
  alignment = 'center',
  children,
  style,
  swiftStyle,
  ...props
}: ZStackProps) {
  if (!zStackAlignments.includes(alignment))
    throw new Error(`iOS.ZStack alignment must be one of ${zStackAlignments.join(', ')}`)
  assertNoGreedyContainer(children, 'iOS.ZStack')
  assertOneNativeChildren(children, 'iOS.ZStack')
  return (
    <NativeZStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeZStack>
  )
}
