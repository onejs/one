import {
  codegenNativeComponent,
  type CodegenTypes,
  type ColorValue,
  type ViewProps,
} from 'react-native'

type NativeSheetDetent = Readonly<{ type: string; value: CodegenTypes.Double }>
interface NativeProps extends ViewProps {
  isPresented: boolean
  acknowledgedEvent: CodegenTypes.Int32
  revision: CodegenTypes.Int32
  detents: ReadonlyArray<NativeSheetDetent>
  selectedDetentType: string
  selectedDetentValue: CodegenTypes.Double
  acknowledgedDetentEvent: CodegenTypes.Int32
  detentRevision: CodegenTypes.Int32
  interactiveDismissDisabled: boolean
  presentationDragIndicator: string
  presentationBackground?: ColorValue
  presentationCornerRadius?: CodegenTypes.WithDefault<CodegenTypes.Double, -1>
  presentationBackgroundInteraction: string
  presentationBackgroundInteractionDetentType: string
  presentationBackgroundInteractionDetentValue: CodegenTypes.Double
  presentationContentInteraction: string
  presentationSizing: string
  presentation: string
  colorScheme: string
  onNativeSheetIsPresentedChange?: CodegenTypes.DirectEventHandler<
    Readonly<{
      isPresented: boolean
      eventCount: CodegenTypes.Int32
      revision: CodegenTypes.Int32
    }>
  >
  onNativeSheetDismiss?: CodegenTypes.DirectEventHandler<
    Readonly<{ revision: CodegenTypes.Int32 }>
  >
  onNativeSheetDetentChange?: CodegenTypes.DirectEventHandler<
    Readonly<{
      type: string
      value: CodegenTypes.Double
      eventCount: CodegenTypes.Int32
      revision: CodegenTypes.Int32
    }>
  >
}
export default codegenNativeComponent<NativeProps>('OneNativeSheet')
