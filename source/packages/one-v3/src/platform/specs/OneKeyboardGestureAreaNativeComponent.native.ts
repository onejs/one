import { codegenNativeComponent, type ViewProps, type CodegenTypes } from 'react-native'

export interface NativeProps extends ViewProps {
  interpolator?: CodegenTypes.WithDefault<'linear' | 'ios', 'linear'>
  showOnSwipeUp?: boolean
  enableSwipeToDismiss?: boolean
  offset?: CodegenTypes.Double
  textInputNativeID?: string
}

export default codegenNativeComponent<NativeProps>('OneKeyboardGestureArea')
