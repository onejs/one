import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { assertSwiftUIValue } from '../generated/swiftui'
import NativeControlGroup from '../specs/OneNativeControlGroupNativeComponent.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'
import type { ControlGroupProps } from '../groupTypes'

export function ControlGroup({
  label = '',
  systemImage = '',
  controlGroupStyle = 'automatic',
  children,
  style,
  swiftStyle,
  ...props
}: ControlGroupProps) {
  if (typeof label !== 'string' || typeof systemImage !== 'string')
    throw new Error('iOS.ControlGroup label and systemImage must be strings')
  assertSwiftUIValue(
    'iOS.ControlGroup.controlGroupStyle',
    'ControlGroupStyle',
    controlGroupStyle,
    swiftSystemVersion(),
  )
  assertOneNativeChildren(children, 'iOS.ControlGroup')
  return (
    <NativeControlGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      label={label}
      systemImage={systemImage}
      controlGroupStyle={controlGroupStyle}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeControlGroup>
  )
}
