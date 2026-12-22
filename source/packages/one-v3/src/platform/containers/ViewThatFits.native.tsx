import {
  InsideContainer,
  assertOneNativeChildren,
  assertNoGreedyContainer,
  swiftStyleProps,
} from '../containerShared.native'
import { viewThatFitsAxes, type ViewThatFitsProps } from '../groupTypes'
import NativeViewThatFits from '../specs/OneNativeViewThatFitsNativeComponent.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'

export function ViewThatFits({
  axes = 'both',
  children,
  style,
  swiftStyle,
  ...props
}: ViewThatFitsProps) {
  if (swiftSystemVersion() < 16)
    throw new Error('iOS.ViewThatFits requires iOS 16 or newer')
  if (!viewThatFitsAxes.includes(axes))
    throw new Error(`iOS.ViewThatFits axes must be one of ${viewThatFitsAxes.join(', ')}`)
  assertOneNativeChildren(children, 'iOS.ViewThatFits')
  assertNoGreedyContainer(children, 'iOS.ViewThatFits')
  return (
    <NativeViewThatFits
      {...props}
      {...swiftStyleProps(swiftStyle)}
      axes={axes}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeViewThatFits>
  )
}

// a button renders text from its label props or a custom label view from its
// children, never both: children are the whole Button(action:) label, so any text
// label content alongside them is ambiguous and fails here instead of in SwiftUI.
// the label props build the same children, so SwiftUI draws one label either way.
