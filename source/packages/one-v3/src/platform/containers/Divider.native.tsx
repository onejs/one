import { Children, useContext } from 'react'
import { InsideContainer, swiftStyleProps } from '../containerShared.native'
import NativeDivider from '../specs/OneNativeDividerNativeComponent.native'
import type { DividerProps } from '../groupTypes'

export function Divider({ children, style, swiftStyle, ...props }: DividerProps) {
  const inside = useContext(InsideContainer)
  if (Children.toArray(children).length > 0)
    throw new Error('iOS.Divider holds no content')
  return (
    <NativeDivider
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={
        inside ? style : [{ alignSelf: 'stretch', height: 1 / devicePixelRatio }, style]
      }
    />
  )
}
