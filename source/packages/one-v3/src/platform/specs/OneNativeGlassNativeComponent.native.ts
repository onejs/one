import {
  codegenNativeComponent,
  type CodegenTypes,
  type ColorValue,
  type ProcessedColorValue,
  type ViewProps,
} from 'react-native'

type OneNativeStyleNative = Readonly<{
  fontSize?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  fontWeight?: string
  fontDesign?: string
  textStyle?: string
  foregroundStyle?: ProcessedColorValue
  tint?: ProcessedColorValue
  background?: ProcessedColorValue
  padding?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  paddingTop?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  paddingLeading?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  paddingBottom?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  paddingTrailing?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  width?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  height?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  minWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  idealWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  maxWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  minHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  idealHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  maxHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  cornerRadius?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  opacity?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  borderColor?: ProcessedColorValue
  borderWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  glassEffect?: string
  glassEffectInteractive?: boolean
  glassEffectTint?: ProcessedColorValue
  glassEffectShape?: string
  material?: string
  sdkModifiers?: string
}>
interface NativeProps extends ViewProps {
  glassEffect?: string
  interactive?: boolean
  shape?: string
  cornerRadius?: CodegenTypes.Double
  tint?: ColorValue
  swiftStyle?: OneNativeStyleNative
  onNativeSDKEvent?: CodegenTypes.DirectEventHandler<
    Readonly<{ name: string; value: string }>
  >
}
export default codegenNativeComponent<NativeProps>('OneNativeGlass')
