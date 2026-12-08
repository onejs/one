import { isValidElement, useEffect } from 'react'
import { View } from '../hostView.native'
import NativeMask from '../specs/OneNativeMaskNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import type { MaskProps } from './types'

let warnedInvalidMask = false

// arbitrary-element mask, masked-view compatible: the mask subtree mounts
// as the first child (absolute fill, no touches) and the primitive applies
// it as the content's alpha mask without displaying it.
export function Mask(props: MaskProps) {
  const { maskElement, style, children, ...viewProps } = props
  const validMask = isValidElement(maskElement)
  useEffect(() => {
    if (!validMask && !warnedInvalidMask) {
      warnedInvalidMask = true
      console.warn(
        'Mask: invalid `maskElement` prop was passed to Mask. ' +
          'expected a React element. no mask will render.',
      )
    }
  }, [validMask])
  if (!validMask) {
    return (
      <View style={style} {...nativeViewProps(viewProps)}>
        {children}
      </View>
    )
  }
  return (
    <NativeMask style={style} {...nativeViewProps(viewProps)}>
      <View
        pointerEvents="none"
        style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0 }}
      >
        {maskElement}
      </View>
      {children}
    </NativeMask>
  )
}
