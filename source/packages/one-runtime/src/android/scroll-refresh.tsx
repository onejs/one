import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { cloneElement, isValidElement, type ReactElement } from 'react'
import splitLayoutProps from 'react-native/Libraries/StyleSheet/splitLayoutProps'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { ScrollViewProps } from '../react-native/scroll-view'
import type { NativeStyle } from '@one/runtime/core/style/schema-source'

export function androidScrollRefresh(props: ScrollViewProps, horizontal: boolean) {
  const refresh = props.refreshControl
  if (horizontal || !isValidElement<{ style?: StyleProp<NativeStyle> }>(refresh)) return
  const { inner, outer } = splitLayoutProps(flattenStyleObject<NativeStyle>(props.style))
  return {
    props: {
      ...props,
      style: inner,
      nestedScrollEnabled: props.nestedScrollEnabled ?? true,
    },
    wrap(baseStyle: NativeStyle, view: ReactElement) {
      return cloneElement(refresh, { style: [baseStyle, outer] }, view)
    },
  }
}
