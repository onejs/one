import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
// the component a device build answers a `.swift` import with: the swift
// package compiled into the app, rendered by its registered view or by one of
// its typed views.
import { NativeSwiftView } from '@one/runtime/ios/native-swift-view'
import { useNativeSourceProps } from '../native-source/wireProps.native'
import type { InlineStyle } from '../../style'
import type { SwiftPackageViewProps } from './types'

export type { SwiftPackageViewProps } from './types'

export function SwiftPackageView({
  packageName,
  view,
  contractHash,
  props,
  fill,
  wires,
}: SwiftPackageViewProps) {
  const keyed = useNativeSourceProps(props, wires, view !== '')
  const style = flattenStyleObject<InlineStyle>(props.style)
  const fills = fill || Number(style?.flex) > 0 || Number(style?.flexGrow) > 0
  return (
    <NativeSwiftView
      packageName={packageName}
      view={view}
      contractHash={contractHash}
      // a typed view's host learns which callbacks the element passed
      props={keyed.text}
      fill={fills}
      onHostEvent={keyed.onHostEvent}
      style={fill ? { flex: 1 } : style}
    />
  )
}
