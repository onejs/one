import type {
  DocumentCameraError,
  DocumentCameraImageFields,
  DocumentCameraScanFields,
} from '../contracts/OneDocumentCamera'
import type { HybridObject } from 'react-native-nitro-modules/lib/typescript/HybridObject'

export interface DocumentCameraImage
  extends HybridObject<{ ios: 'swift' }>, DocumentCameraImageFields {}
export interface DocumentCameraScan
  extends HybridObject<{ ios: 'swift' }>, DocumentCameraScanFields {
  imageOfPage(at: number): DocumentCameraImage
}
export interface OneDocumentCamera extends HybridObject<{ ios: 'swift' }> {
  readonly isSupported: boolean
  present(
    animated: boolean,
    didFinish: (scan: DocumentCameraScan) => void,
    didCancel: () => void,
    didFail: (error: DocumentCameraError) => void,
  ): Promise<void>
  dismiss(animated: boolean): Promise<void>
}
