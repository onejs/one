import { codegenNativeComponent, type ViewProps, type CodegenTypes } from 'react-native'

export interface NativeProps extends ViewProps {}

export default codegenNativeComponent<NativeProps>('OneKeyboardToolbarGroupView')
