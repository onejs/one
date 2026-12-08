import { codegenNativeCommands } from 'react-native'
import { codegenNativeComponent } from 'react-native'
import type * as React from 'react'
import type { HostComponent, ViewProps } from 'react-native'
import type { CodegenTypes } from 'react-native'

interface NativeProps extends ViewProps {
  active: boolean
  facing: string
  codeTypes: ReadonlyArray<string>
  flash: string
  enableTorch: boolean
  zoom: CodegenTypes.Double
  zoomValue?: string
  fps?: CodegenTypes.Double
  hdr?: boolean
  stabilization?: string
  // a frame processor worker's channel (core-abi/native/PeachFrames.h), 0 for none
  frameChannel?: CodegenTypes.Int32
  onNativeCameraState?: CodegenTypes.DirectEventHandler<Readonly<{ state: string }>>
  onNativeCameraCode?: CodegenTypes.DirectEventHandler<
    Readonly<{
      type: string
      data: string
      bounds?: Readonly<{
        x: CodegenTypes.Double
        y: CodegenTypes.Double
        width: CodegenTypes.Double
        height: CodegenTypes.Double
      }>
    }>
  >
  // error is empty on success, otherwise "<code>: <message>".
  onNativeCameraPicture?: CodegenTypes.DirectEventHandler<
    Readonly<{
      requestId: CodegenTypes.Int32
      uri: string
      width: CodegenTypes.Int32
      height: CodegenTypes.Int32
      base64: string
      error: string
    }>
  >
  onNativeCameraRecording?: CodegenTypes.DirectEventHandler<
    Readonly<{
      requestId: CodegenTypes.Int32
      uri: string
      duration: CodegenTypes.Double
      width: CodegenTypes.Int32
      height: CodegenTypes.Int32
      error: string
    }>
  >
}

interface NativeCommands {
  takePicture(
    viewRef: React.ElementRef<HostComponent<NativeProps>>,
    requestId: CodegenTypes.Int32,
    quality: CodegenTypes.Double,
    base64: boolean,
  ): void
  startRecording(
    viewRef: React.ElementRef<HostComponent<NativeProps>>,
    requestId: CodegenTypes.Int32,
    audio: boolean,
  ): void
  stopRecording(
    viewRef: React.ElementRef<HostComponent<NativeProps>>,
    requestId: CodegenTypes.Int32,
  ): void
}

export const Commands = codegenNativeCommands<NativeCommands>({
  supportedCommands: ['takePicture', 'startRecording', 'stopRecording'],
})

export default codegenNativeComponent<NativeProps>('OneNativeCamera')
