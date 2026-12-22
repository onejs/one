import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import {
  gridVerticalAlignments,
  gridItems,
  gridSpacing,
  type LazyHGridProps,
} from '../gridTypes'
import NativeLazyHGrid from '../specs/OneNativeLazyHGridNativeComponent.native'

export function LazyHGrid({
  rows,
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyHGridProps) {
  if (!gridVerticalAlignments.includes(alignment))
    throw new Error('iOS.LazyHGrid alignment must be a SwiftUI VerticalAlignment')
  assertOneNativeChildren(children, 'iOS.LazyHGrid')
  return (
    <NativeLazyHGrid
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      rows={gridItems(rows, 'iOS.LazyHGrid')}
      alignment={alignment}
      spacing={gridSpacing(spacing, 'iOS.LazyHGrid')}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyHGrid>
  )
}
