import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { gridAlignments, gridSpacing, type GridProps } from '../gridTypes'
import NativeGrid from '../specs/OneNativeGridNativeComponent.native'

export function Grid({
  alignment = 'center',
  horizontalSpacing,
  verticalSpacing,
  children,
  style,
  swiftStyle,
  ...props
}: GridProps) {
  if (!gridAlignments.includes(alignment))
    throw new Error('iOS.Grid alignment must be a SwiftUI Alignment')
  assertOneNativeChildren(children, 'iOS.Grid')
  return (
    <NativeGrid
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      horizontalSpacing={gridSpacing(horizontalSpacing, 'iOS.Grid horizontal')}
      verticalSpacing={gridSpacing(verticalSpacing, 'iOS.Grid vertical')}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGrid>
  )
}
