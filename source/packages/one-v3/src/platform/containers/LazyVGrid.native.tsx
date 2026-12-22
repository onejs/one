import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import {
  gridHorizontalAlignments,
  gridItems,
  gridSpacing,
  type LazyVGridProps,
} from '../gridTypes'
import NativeLazyVGrid from '../specs/OneNativeLazyVGridNativeComponent.native'

export function LazyVGrid({
  columns,
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyVGridProps) {
  if (!gridHorizontalAlignments.includes(alignment))
    throw new Error('iOS.LazyVGrid alignment must be leading, center, or trailing')
  assertOneNativeChildren(children, 'iOS.LazyVGrid')
  return (
    <NativeLazyVGrid
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      columns={gridItems(columns, 'iOS.LazyVGrid')}
      alignment={alignment}
      spacing={gridSpacing(spacing, 'iOS.LazyVGrid')}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyVGrid>
  )
}
