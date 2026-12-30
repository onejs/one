import { codegenNativeComponent } from 'react-native'
import type { ViewProps } from 'react-native'
import type { CodegenTypes } from 'react-native'

interface NativeProps extends ViewProps {
  // the registry id OneNativeViews returned for a UIView or UIViewController handle
  viewId: CodegenTypes.Double
  // raised to measure the view again
  measureRevision?: CodegenTypes.WithDefault<CodegenTypes.Int32, 0>
}

export default codegenNativeComponent<NativeProps>('OneNativeUIKitHost')
