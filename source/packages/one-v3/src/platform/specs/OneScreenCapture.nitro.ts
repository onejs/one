import type { ScreenCaptureResult, ScreenCaptureState } from '../screen-capture/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneScreenCapture extends HybridObject<{
  ios: 'swift'
  android: 'kotlin'
}> {
  getState(): Promise<ScreenCaptureState>
  captureWindow(): Promise<ScreenCaptureResult>
  captureView(viewTag: number): Promise<ScreenCaptureResult>
  addStateListener(onChange: (state: ScreenCaptureState) => void): () => void
  addScreenshotListener(onScreenshot: (timestampMs: number) => void): () => void
  prevent(): Promise<void>
  allow(): Promise<void>
  isPrevented(): Promise<boolean>
}
