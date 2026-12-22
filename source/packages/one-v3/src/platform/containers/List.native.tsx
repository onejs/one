import {
  InsideContainer,
  assertOneNativeChildren,
  markGreedyContainer,
  swiftStyleProps,
} from '../containerShared.native'
import { assertSwiftUIValue } from '../generated/swiftui'
import NativeList from '../specs/OneNativeListNativeComponent.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'
import { viewportStyle } from '../viewportStyle.native'
import type { ListProps } from '../listTypes'

export function List({
  listStyle = 'automatic',
  children,
  selection,
  onSelectionChange,
  swiftStyle,
  style,
  ...props
}: ListProps) {
  assertSwiftUIValue('iOS.List.listStyle', 'ListStyle', listStyle, swiftSystemVersion())
  if (
    selection !== undefined &&
    (!Array.isArray(selection) ||
      selection.some((value) => typeof value !== 'string') ||
      new Set(selection).size !== selection.length)
  )
    throw new Error('iOS.List selection must contain unique string tags')
  assertOneNativeChildren(children, 'iOS.List')
  return (
    <NativeList
      {...props}
      style={viewportStyle(style)}
      listStyle={listStyle}
      selection={JSON.stringify(selection ?? [])}
      selectionIsControlled={selection !== undefined}
      {...swiftStyleProps(swiftStyle)}
      onNativeListSelectionChange={({ nativeEvent }) => {
        const next: unknown = JSON.parse(nativeEvent.selection)
        if (
          !Array.isArray(next) ||
          next.some((value) => typeof value !== 'string') ||
          new Set(next).size !== next.length
        )
          throw new Error('iOS.List received an invalid native selection')
        onSelectionChange?.(next)
      }}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeList>
  )
}
markGreedyContainer(List, 'iOS.List')
