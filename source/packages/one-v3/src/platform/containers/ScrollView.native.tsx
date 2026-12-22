import {
  InsideContainer,
  assertOneNativeChildren,
  markGreedyContainer,
  swiftStyleProps,
} from '../containerShared.native'
import { scrollViewAxes, type ScrollViewProps } from '../listTypes'
import NativeScrollView from '../specs/OneNativeScrollViewNativeComponent.native'
import { viewportStyle } from '../viewportStyle.native'

export function ScrollView({
  axes = 'vertical',
  showsIndicators = true,
  children,
  swiftStyle,
  style,
  ...props
}: ScrollViewProps) {
  if (!scrollViewAxes.includes(axes))
    throw new Error(`iOS.ScrollView axes must be one of ${scrollViewAxes.join(', ')}`)
  assertOneNativeChildren(children, 'iOS.ScrollView')
  return (
    <NativeScrollView
      {...props}
      style={viewportStyle(style)}
      axes={axes}
      showsIndicators={showsIndicators}
      {...swiftStyleProps(swiftStyle)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeScrollView>
  )
}
markGreedyContainer(ScrollView, 'iOS.ScrollView')
