import {
  InsideContainer,
  assertOneNativeChildren,
  markGreedyContainer,
  nativeEnvironmentProps,
  swiftStyleProps,
} from '../containerShared.native'
import NativeForm from '../specs/OneNativeFormNativeComponent.native'
import type { FormProps } from '../generated/containerTypes'

const formSizings = ['fill', 'content'] as const

export function Form({
  children,
  style,
  sizing = 'fill',
  colorScheme,
  dynamicTypeSize,
  controlSize,
  locale,
  tint,
  isEnabled,
  swiftStyle,
  ...props
}: FormProps) {
  if (!formSizings.includes(sizing))
    throw new Error(`iOS.Form sizing must be one of ${formSizings.join(', ')}`)
  assertOneNativeChildren(children, 'iOS.Form')
  return (
    // sizing is structural: a remount keeps a fill form from inheriting a content
    // height Yoga pinned, and a content form from inheriting a fill box.
    <NativeForm
      key={sizing}
      {...props}
      {...nativeEnvironmentProps({
        colorScheme,
        dynamicTypeSize,
        controlSize,
        locale,
        tint,
        isEnabled,
      })}
      sizing={sizing}
      {...swiftStyleProps(swiftStyle)}
      style={
        sizing === 'content' ? [{ alignSelf: 'stretch' }, style] : [{ flex: 1 }, style]
      }
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeForm>
  )
}
markGreedyContainer(Form, 'iOS.Form')
