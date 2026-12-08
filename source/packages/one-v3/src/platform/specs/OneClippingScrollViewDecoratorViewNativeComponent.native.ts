import { codegenNativeComponent, type ViewProps, type CodegenTypes } from 'react-native'

export interface NativeProps extends ViewProps {
  contentInsetBottom: CodegenTypes.Double
  contentInsetTop: CodegenTypes.Double
  applyWorkaroundForContentInsetHitTestBug?: boolean
}

export default codegenNativeComponent<NativeProps>('OneClippingScrollViewDecoratorView')
