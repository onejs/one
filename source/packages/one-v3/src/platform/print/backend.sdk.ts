import 'one/ios/UIKit/UIWindow'
import 'one/ios/UIKit/UIViewController'
import 'one/ios/UIKit/UIView'
import { FileManager } from 'one/ios/Foundation/FileManager'
import { NSError } from 'one/ios/Foundation/NSError'
import { NSURL } from 'one/ios/Foundation/NSURL'
import { PDFDocument } from 'one/ios/PDFKit/PDFDocument'
import { UIApplication } from 'one/ios/UIKit/UIApplication'
import { UIPrintInfo } from 'one/ios/UIKit/UIPrintInfo'
import { UIPrintInteractionController } from 'one/ios/UIKit/UIPrintInteractionController'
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
  return UIPrintInteractionController.isPrintingAvailable
}

async function printPdf(fileUri: string, jobName?: string): Promise<PrintResult> {
  if (busy) throw failure('E_PRINT_BUSY', 'a print sheet is already open')
  busy = true
  try {
    if (jobName === '') throw failure('E_PRINT_INPUT', 'jobName must be non-empty')
    if (!(await isAvailable()))
      throw failure('E_PRINT_UNAVAILABLE', 'printing is unavailable')
    const url = NSURL.initString(fileUri)
    if (
      !url ||
      !url.isFileURL ||
      (url.host !== null && url.host !== '' && url.host !== 'localhost') ||
      url.query !== null ||
      url.fragment !== null
    ) {
      throw failure('E_PRINT_URI', 'a local file:// URI is required')
    }
    const file = FileManager.default.fileExistsAtPathIsDirectory(url.path ?? '')
    if (!file.$ret || file.$out.isDirectory)
      throw failure('E_PRINT_FILE', 'PDF file does not exist')
    const document = PDFDocument.initUrl(fileUri)
    if (!document || document.pageCount < 1)
      throw failure('E_PRINT_PDF', 'file is not a nonempty PDF')
    const application = await UIApplication.shared
    const window = await application.keyWindow
    let presenter = window ? await window.rootViewController : null
    while (presenter) {
      const next = await presenter.presentedViewController
      if (!next) break
      presenter = next
    }
    const view = presenter ? await presenter.view : null
    if (
      !presenter ||
      !view ||
      !(await view.window) ||
      (await application.applicationState) !== 'active' ||
      (await presenter.isBeingDismissed) ||
      (await presenter.isBeingPresented) ||
      (await presenter.transitionCoordinator) !== null
    ) {
      throw failure('E_PRINT_PRESENTATION', 'no active view controller')
    }
    const controller = await UIPrintInteractionController.shared
    const info = await UIPrintInfo.initDictionary()
    await info.setOutputType('general')
    await info.setJobName(
      jobName ?? NSURL.initString(url.deletingPathExtension!)!.lastPathComponent!,
    )
    await controller.setPrintInfo(info)
    await controller.setPrintingItem(url)
    try {
      return await new Promise<PrintResult>((resolve, reject) => {
        let finished = false
        void controller
          .presentAnimatedCompletionHandler(true, (_controller, completed, error) => {
            if (finished) return
            finished = true
            if (error)
              reject(
                failure(
                  'E_PRINT_FAILED',
                  new NSError(error.$handle).localizedDescription,
                ),
              )
            else resolve({ completed })
          })
          .then((presented) => {
            if (finished || presented) return
            finished = true
            reject(failure('E_PRINT_PRESENTATION', 'system print sheet did not open'))
          })
          .catch((error) => {
            if (finished) return
            finished = true
            reject(error)
          })
      })
    } finally {
      await controller.setPrintingItem(null)
    }
  } finally {
    busy = false
  }
}

export function printNative() {
  return { isAvailable, printPdf }
}
