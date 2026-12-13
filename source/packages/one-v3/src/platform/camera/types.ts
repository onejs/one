import type { Value } from '../valueContract'
import type { WebViewProps } from '../viewAttributes'

export type CameraFacing = 'back' | 'front'

export type CameraCodeType =
  | 'qr'
  | 'ean13'
  | 'ean8'
  | 'upce'
  | 'code128'
  | 'code39'
  | 'code93'
  | 'pdf417'
  | 'aztec'
  | 'dataMatrix'

export type CameraState =
  | 'inactive'
  | 'permission-required'
  | 'unavailable'
  | 'ready'
  | 'unsupported'
  | 'failed'

export interface CameraCode {
  type: CameraCodeType
  data: string
  bounds?: { x: number; y: number; width: number; height: number }
}

export type CameraFlashMode = 'off' | 'on' | 'auto'

export interface CameraFrame {
  width: number
  height: number
  format: 'RGBA'
  bytesPerRow: number
  // valid only until the processor's promise settles
  data: Uint8Array
  // microseconds, as VideoFrame.timestamp
  timestamp: number
}

// Result is what the processor returns besides undefined, which reports nothing
export interface CameraProps<Result = unknown> extends WebViewProps {
  frameProcessor?: (frame: CameraFrame) => Promise<Result | undefined>
  frameWidth?: number
  onFrameResult?: (result: Result) => void
  active?: boolean
  facing?: CameraFacing
  codeTypes?: readonly CameraCodeType[]
  flash?: CameraFlashMode
  torch?: boolean
  zoom?: number | Value<number>
  fps?: number
  hdr?: boolean
  stabilization?: 'off' | 'standard' | 'cinematic'
  onStateChange?: (state: CameraState) => void
  onCodeScanned?: (code: CameraCode) => void
}

export interface CameraPictureOptions {
  quality?: number
  base64?: boolean
}

export interface CameraCapturedPicture {
  uri: string
  width: number
  height: number
  format: 'jpg'
  base64?: string
}

export interface CameraRecordingOptions {
  audio?: boolean
}

export interface CameraRecording {
  uri: string
  duration: number
  width: number
  height: number
}

export interface CameraTake {
  // settles once per take, when stopRecording() ends it or the camera stops it
  finished: Promise<CameraRecording>
}

export interface CameraHandle {
  takePicture(options?: CameraPictureOptions): Promise<CameraCapturedPicture>
  startRecording(options?: CameraRecordingOptions): Promise<CameraTake>
  stopRecording(): Promise<CameraRecording>
}
