import { Children } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import NativeLink from '../specs/OneNativeLinkNativeComponent.native'
import type { LinkProps } from '../groupTypes'

export function Link({
  destination,
  label = '',
  children,
  style,
  swiftStyle,
  ...props
}: LinkProps) {
  if (typeof destination !== 'string' || !destination)
    throw new Error('iOS.Link destination must be a non-empty string')
  try {
    new URL(destination)
  } catch {
    throw new Error('iOS.Link destination must be a parseable URL')
  }
  // composed children win over the label string, so a conditional label view falls
  // back to the label when it is absent.
  if (Children.toArray(children).length === 0 && !label)
    throw new Error('iOS.Link needs a label or children')
  assertOneNativeChildren(children, 'iOS.Link')
  return (
    <NativeLink
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      destination={destination}
      label={label}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLink>
  )
}
