import { Children } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { Image, Label, Text } from '../generated/Controls.native'
import { assertSwiftUIValue } from '../generated/swiftui'
import NativeButton from '../specs/OneNativeButtonNativeComponent.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'
import type { ButtonProps } from '../generated/containerTypes'

export function Button({
  onPress,
  label = '',
  systemImage = '',
  buttonRole = '',
  children,
  swiftStyle,
  style,
  ...props
}: ButtonProps) {
  if (typeof label !== 'string') throw new Error('Button label must be a string')
  const hasChildren = Children.toArray(children).length > 0
  if (hasChildren && (label !== '' || systemImage !== ''))
    throw new Error('iOS.Button takes either a label or children')
  if (!label && !systemImage && !hasChildren)
    throw new Error('Button needs a label, a systemImage, or both')
  if (buttonRole)
    assertSwiftUIValue(
      'iOS.Button.buttonRole',
      'ButtonRole',
      buttonRole,
      swiftSystemVersion(),
    )
  assertOneNativeChildren(children, 'iOS.Button')
  // an icon-only button shows the image alone, so no title spacing is reserved
  const content = hasChildren ? (
    children
  ) : label && systemImage ? (
    <Label label={label} systemImage={systemImage} />
  ) : systemImage ? (
    <Image systemName={systemImage} />
  ) : (
    <Text text={label} />
  )
  return (
    <NativeButton
      {...props}
      style={style}
      {...swiftStyleProps(swiftStyle)}
      buttonRole={buttonRole}
      onNativeButtonPress={() => onPress?.()}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeButton>
  )
}
