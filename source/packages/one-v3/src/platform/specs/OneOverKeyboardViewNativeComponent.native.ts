import { codegenNativeComponent, type ViewProps, type CodegenTypes } from 'react-native'

export interface NativeProps extends ViewProps {
  visible?: boolean
}

export default codegenNativeComponent<NativeProps>('OneOverKeyboardView', {
  interfaceOnly: true,
})
