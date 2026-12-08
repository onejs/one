import type {
  DataScannerItemType,
  DataScannerQualityLevel,
  DataScannerTextContentType,
  DataScannerScanningUnavailable,
  DataScannerRecognizedDataType,
  DataScannerConfiguration,
  DataScannerPoint,
  DataScannerRect,
  DataScannerBounds,
  DataScannerRecognizedItem,
} from '../data-scanner/contracts'
import type { DocumentCameraImage } from './OneDocumentCamera.nitro'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneDataScanner extends HybridObject<{ ios: 'swift' }> {
  readonly isSupported: boolean
  readonly isAvailable: boolean
  readonly supportedTextRecognitionLanguages: string[]
  configure(configuration: DataScannerConfiguration): void
  setDelegate(
    didZoom: () => void,
    didTapOn: (item: DataScannerRecognizedItem) => void,
    didAdd: (
      items: DataScannerRecognizedItem[],
      allItems: DataScannerRecognizedItem[],
    ) => void,
    didUpdate: (
      items: DataScannerRecognizedItem[],
      allItems: DataScannerRecognizedItem[],
    ) => void,
    didRemove: (
      items: DataScannerRecognizedItem[],
      allItems: DataScannerRecognizedItem[],
    ) => void,
    becameUnavailable: (error: DataScannerScanningUnavailable) => void,
  ): void
  regionOfInterest?: DataScannerRect
  readonly isScanning: boolean
  getMinZoomFactor(): number
  getMaxZoomFactor(): number
  zoomFactor: number
  present(animated: boolean): Promise<void>
  dismiss(animated: boolean): Promise<void>
  startScanning(): void
  stopScanning(): void
  capturePhoto(): Promise<DocumentCameraImage>
  subscribeRecognizedItems(
    onItems: (items: DataScannerRecognizedItem[]) => void,
    onEnd: () => void,
  ): number
  unsubscribeRecognizedItems(id: number): void
}
