export type DataScannerItemType = 'text' | 'barcode'
export type DataScannerQualityLevel = 'balanced' | 'fast' | 'accurate'
export type DataScannerTextContentType =
  | 'dateTimeDuration'
  | 'emailAddress'
  | 'flightNumber'
  | 'fullStreetAddress'
  | 'shipmentTrackingNumber'
  | 'telephoneNumber'
  | 'URL'
  | 'currency'
export type DataScannerScanningUnavailable = 'unsupported' | 'cameraRestricted'
export interface DataScannerRecognizedDataType {
  type: DataScannerItemType
  languages?: string[]
  textContentType?: DataScannerTextContentType
  symbologies?: string[]
}
export interface DataScannerConfiguration {
  recognizedDataTypes: DataScannerRecognizedDataType[]
  qualityLevel: DataScannerQualityLevel
  recognizesMultipleItems: boolean
  isHighFrameRateTrackingEnabled: boolean
  isPinchToZoomEnabled: boolean
  isGuidanceEnabled: boolean
  isHighlightingEnabled: boolean
}
export interface DataScannerPoint {
  x: number
  y: number
}
export interface DataScannerRect {
  x: number
  y: number
  width: number
  height: number
}
export interface DataScannerBounds {
  topLeft: DataScannerPoint
  topRight: DataScannerPoint
  bottomRight: DataScannerPoint
  bottomLeft: DataScannerPoint
}
// associated values adapt to tagged objects; observation objects remain native.
export interface DataScannerRecognizedItem {
  type: DataScannerItemType
  id: string
  bounds: DataScannerBounds
  transcript?: string
  payloadStringValue?: string
}
