import { codegenNativeComponent, type ViewProps } from 'react-native'

export default codegenNativeComponent<ViewProps & { hostName: string; name: string }>(
  'OneNativePortalView',
  { interfaceOnly: true },
)
