import { codegenNativeComponent } from 'react-native'
import type { ViewProps } from 'react-native'
import type { CodegenTypes } from 'react-native'

interface NativeProps extends ViewProps {
  // the id OneNativeViews reserved for this mount's content view
  contentId: CodegenTypes.Double
  // the registry id OneNativeViews returned for a cell source, zero for none, and the
  // item whose cell shows the content
  sourceId: CodegenTypes.Double
  item: CodegenTypes.Double
  // a fixed height that skips measurement, zero to measure
  height: CodegenTypes.Double
  // the height before the first measurement
  estimatedHeight: CodegenTypes.Double
}

export default codegenNativeComponent<NativeProps>('OneNativeContent', {
  interfaceOnly: true,
})
