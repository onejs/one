import { codegenNativeComponent, type CodegenTypes, type ViewProps } from 'react-native'

interface NativeProps extends ViewProps {
  tint: string
  intensity: CodegenTypes.Double
}
export default codegenNativeComponent<NativeProps>('OneNativeBlur')
