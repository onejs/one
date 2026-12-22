import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeGroupBox from '../specs/OneNativeGroupBoxNativeComponent.native'
import type { GroupBoxProps } from '../groupTypes'

export function GroupBox({
  label,
  children,
  style,
  swiftStyle,
  ...props
}: GroupBoxProps) {
  if (label !== undefined && typeof label !== 'string')
    throw new Error('GroupBox label must be a string when provided')
  assertOneNativeChildren(children, 'iOS.GroupBox')
  return (
    <NativeGroupBox
      {...props}
      {...swiftStyleProps(swiftStyle)}
      label={label ?? ''}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGroupBox>
  )
}
