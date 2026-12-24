import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeSection from '../specs/OneNativeSectionNativeComponent.native'
import type { SectionProps } from '../generated/containerTypes'

export function Section({
  title = '',
  footer = '',
  children,
  swiftStyle,
  style,
  ...props
}: SectionProps) {
  if (typeof title !== 'string' || typeof footer !== 'string')
    throw new Error('iOS.Section title and footer must be strings')
  assertOneNativeChildren(children, 'iOS.Section')
  return (
    <NativeSection
      {...props}
      style={[{ flex: 1 }, style]}
      title={title}
      footer={footer}
      {...swiftStyleProps(swiftStyle)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeSection>
  )
}
