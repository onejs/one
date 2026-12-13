import { callAndroidService } from '../androidService'
import { assertPrintFileUri, assertPrintJobName } from './validate'
import type { PrintResult } from './contracts'

export type { PrintResult }

export const Print = Object.freeze({
  isAvailable: () => callAndroidService<boolean>('Print', 'isAvailable'),
  printPdf(fileUri: string, jobName?: string): Promise<PrintResult> {
    assertPrintFileUri(fileUri)
    assertPrintJobName(jobName)
    return callAndroidService('Print', 'printPdf', { fileUri, jobName })
  },
})
