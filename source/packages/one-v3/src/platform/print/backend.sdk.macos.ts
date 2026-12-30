import { NSPrintInfo } from 'one/macos/AppKit'
import { FileManager, NSURL } from 'one/macos/Foundation'
import { PDFDocument } from 'one/macos/PDFKit'
import { oneError, type OneError } from '../errors'
import type { OneErrorCode } from '../errorCodes'
import type { PrintResult } from './contracts'

let busy = false

function failure(
  code: Extract<OneErrorCode, `E_PRINT_${string}`>,
  detail: string,
): OneError {
  return oneError(code, `Print.printPdf: ${detail}`)
}

async function isAvailable(): Promise<boolean> {
  return Boolean(NSPrintInfo.shared)
}

async function printPdf(fileUri: string, jobName?: string): Promise<PrintResult> {
  if (busy) throw failure('E_PRINT_BUSY', 'a print sheet is already open')
  busy = true
  try {
    if (jobName === '') throw failure('E_PRINT_INPUT', 'jobName must be non-empty')
    const url = NSURL.initString(fileUri)
    if (
      !url?.isFileURL ||
      (url.host && url.host !== 'localhost') ||
      url.query !== null ||
      url.fragment !== null
    )
      throw failure('E_PRINT_URI', 'a local file URL is required')
    const file = FileManager.default.fileExistsAtPathIsDirectory(url.path ?? '')
    if (!file.$ret || file.$out.isDirectory)
      throw failure('E_PRINT_FILE', 'PDF file does not exist')
    const document = PDFDocument.initUrl(fileUri)
    if (!document || document.pageCount < 1)
      throw failure('E_PRINT_PDF', 'file is not a nonempty PDF')
    const operation = document.printOperation(
      NSPrintInfo.shared,
      'pageScaleDownToFit',
      true,
    )
    if (!operation)
      throw failure('E_PRINT_FAILED', 'macOS could not create the print operation')
    await operation.setJobTitle(jobName ?? url.lastPathComponent)
    await operation.setShowsPrintPanel(true)
    return { completed: await operation.run() }
  } finally {
    busy = false
  }
}

export function printNative() {
  return { isAvailable, printPdf }
}
