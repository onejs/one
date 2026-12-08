import { codegenNativeComponent, type CodegenTypes, type ViewProps } from 'react-native'
// the device host for a composable imported from a react native `.kt` file:
// the app's generated view dispatch renders it with the element's props as
// json text, and reports each callback call back as an event.
type KotlinHostEvent = Readonly<{ name: string; args: string }>
type KotlinHostSizeEvent = Readonly<{
  width: CodegenTypes.Double
  height: CodegenTypes.Double
}>

interface NativeProps extends ViewProps {
  // the kotlin source id the bundler derived from the imported file's path
  source: string
  view: string
  contractHash: string
  props: string
  onHostEvent?: CodegenTypes.DirectEventHandler<KotlinHostEvent>
  onHostSizeChange?: CodegenTypes.DirectEventHandler<KotlinHostSizeEvent>
}

export default codegenNativeComponent<NativeProps>('OneKotlinHost', {
  interfaceOnly: true,
})
