import { codegenNativeComponent, type ViewProps, type CodegenTypes } from 'react-native'

export interface NativeProps extends ViewProps {
  enabled?: boolean
  transparent?: boolean
}

export default codegenNativeComponent<NativeProps>('OneKeyboardExtender', {
  excludedPlatforms: ['android'],
})
