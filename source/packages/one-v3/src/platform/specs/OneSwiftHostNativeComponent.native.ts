import { codegenNativeComponent, type CodegenTypes, type ViewProps } from 'react-native'
// the device host for a react native `.swift` import: the package's registered
// view, or one of its typed views, rendered with the importing element's props
// as json text. a typed view reports each callback call back as an event.

type SwiftHostEvent = Readonly<{ name: string; args: string }>

interface NativeProps extends ViewProps {
  packageName: string
  // a typed view's struct name, or empty for the package's @main view
  view: string
  contractHash: string
  props: string
  // a whole swift app: fill the space yoga gives instead of measuring content
  fill: boolean
  onHostEvent?: CodegenTypes.DirectEventHandler<SwiftHostEvent>
}

export default codegenNativeComponent<NativeProps>('OneSwiftHost', {
  interfaceOnly: true,
})
