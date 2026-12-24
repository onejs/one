import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { gridVerticalAlignments, type GridRowProps } from '../gridTypes'
import NativeGridRow from '../specs/OneNativeGridRowNativeComponent.native'

export function GridRow({
  alignment,
  children,
  style,
  swiftStyle,
  ...props
}: GridRowProps) {
  if (alignment !== undefined && !gridVerticalAlignments.includes(alignment))
    throw new Error('iOS.GridRow alignment must be a SwiftUI VerticalAlignment')
  assertOneNativeChildren(children, 'iOS.GridRow')
  return (
    <NativeGridRow
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment ?? ''}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGridRow>
  )
}
