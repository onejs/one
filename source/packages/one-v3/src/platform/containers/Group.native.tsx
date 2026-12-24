import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeGroup from '../specs/OneNativeGroupNativeComponent.native'
import type { GroupProps } from '../groupTypes'

export function Group({ children, style, swiftStyle, ...props }: GroupProps) {
  assertOneNativeChildren(children, 'iOS.Group')
  return (
    <NativeGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGroup>
  )
}
