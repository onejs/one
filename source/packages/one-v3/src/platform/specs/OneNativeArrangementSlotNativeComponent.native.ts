import { codegenNativeComponent } from 'react-native'
import type { ViewProps } from 'react-native'
import type { CodegenTypes } from 'react-native'

interface NativeProps extends ViewProps {
  placement: string
  splitRatio?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinHorizontal?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealHorizontal?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxHorizontal?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinVertical?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealVertical?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxVertical?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitFixedHorizontal?: boolean
  splitFixedVertical?: boolean
  overlayEdge?: string
}

export default codegenNativeComponent<NativeProps>('OneNativeArrangementSlot', {
  interfaceOnly: true,
})
