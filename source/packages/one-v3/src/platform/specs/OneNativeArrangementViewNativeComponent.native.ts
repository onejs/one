import { codegenNativeComponent } from 'react-native'
import type { ProcessedColorValue, ViewProps } from 'react-native'
import type { CodegenTypes } from 'react-native'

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
  arrangementViewStyle?: string
  splitAxes?: string
  overlayAxes?: string
  splitRatio?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinHorizontal?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealHorizontal?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxHorizontal?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinVertical?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealVertical?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxVertical?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMinHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitIdealHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitMaxHeight?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  splitFixedHorizontal?: boolean
  splitFixedVertical?: boolean
  overlayEdge?: string
  swiftStyle?: OneNativeStyleNative
  onNativeSDKEvent?: CodegenTypes.DirectEventHandler<
    Readonly<{ name: string; value: string }>
  >
}

export default codegenNativeComponent<NativeProps>('OneNativeArrangementView')
