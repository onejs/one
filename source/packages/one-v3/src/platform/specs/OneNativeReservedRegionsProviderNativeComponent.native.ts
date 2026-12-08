import { codegenNativeComponent, type CodegenTypes, type ViewProps } from 'react-native'

interface NativeProps extends ViewProps {
  onNativeReservedRegionsChange?: CodegenTypes.DirectEventHandler<
    Readonly<{
      width: CodegenTypes.Double
      height: CodegenTypes.Double
      regions: {
        id: string
        kind: string
        x: CodegenTypes.Double
        y: CodegenTypes.Double
        width: CodegenTypes.Double
        height: CodegenTypes.Double
        marginTop: CodegenTypes.Double
        marginLeft: CodegenTypes.Double
        marginBottom: CodegenTypes.Double
        marginRight: CodegenTypes.Double
        isActive: boolean
      }[]
    }>
  >
}
export default codegenNativeComponent<NativeProps>('OneNativeReservedRegionsProvider')
