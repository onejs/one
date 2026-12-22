import { Children } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { labeledContentProps } from '../labeledContent'
import NativeLabeledContent from '../specs/OneNativeLabeledContentNativeComponent.native'
import type { LabeledContentProps } from '../generated/containerTypes'

export function LabeledContent({
  label,
  value,
  systemImage,
  children,
  style,
  swiftStyle,
  ...props
}: LabeledContentProps) {
  const content = labeledContentProps({
    label,
    value,
    systemImage,
    hasChildren: Children.toArray(children).length > 0,
  })
  assertOneNativeChildren(children, 'iOS.LabeledContent')
  return (
    <NativeLabeledContent
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      label={content.label}
      value={content.value}
      systemImage={content.systemImage}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLabeledContent>
  )
}
