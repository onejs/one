import type { PrintResult } from '../print/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OnePrint extends HybridObject<{ android: 'kotlin' }> {
  isAvailable(): Promise<boolean>
  printPdf(fileUri: string, jobName?: string): Promise<PrintResult>
}
