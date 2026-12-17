import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { NativeViewContext } from '@one/runtime/react-native/native-view-context'
import { View, type ViewProps } from '@one/runtime/react-native/View'
import { forwardRef, useContext } from 'react'
import type { NativeViewConfig } from '../../../peach-globals/src/nativeViewContract'
import type { SootSimStyle } from '../../src/engine/types'

export function configuredView(config: NativeViewConfig) {
  const attributes = config.validAttributes?.style ?? {}
  const processStyle = (style: ViewProps['style']) => {
    const result = { ...flattenStyleObject<SootSimStyle>(style) }
    for (const [name, attribute] of Object.entries(attributes))
      if (
        attribute !== null &&
        typeof attribute === 'object' &&
        attribute.process &&
        name in result
      )
        Reflect.set(result, name, attribute.process(Reflect.get(result, name)))
    return result
  }
  const hiddenStyle = processStyle({ display: 'none' })
  return forwardRef<unknown, ViewProps>(function ConfiguredView(props, ref) {
    const host = useContext(NativeViewContext).View
    const style = processStyle(props.style)
    return (
      <View
        {...props}
        ref={ref}
        style={
          typeof host === 'string'
            ? [style, { _ignoresSuspenseHide: hiddenStyle.display !== 'none' }]
            : style
        }
        __peachHiddenStyle={hiddenStyle}
      />
    )
  })
}
