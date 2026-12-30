import 'one/ios/UIKit/UIWindow'
import 'one/ios/UIKit/UIViewController'
import 'one/ios/UIKit/UIView'
import 'one/ios/UIKit/UIPopoverPresentationController'
import { CharacterSet } from 'one/ios/Foundation/CharacterSet'
import { FileManager } from 'one/ios/Foundation/FileManager'
import { NSError } from 'one/ios/Foundation/NSError'
import { NSString } from 'one/ios/Foundation/NSString'
import { NSURL } from 'one/ios/Foundation/NSURL'
import { UIActivityViewController } from 'one/ios/UIKit/UIActivityViewController'
import { UIApplication } from 'one/ios/UIKit/UIApplication'
import { oneError, type OneError } from '../errors'
import type { OneErrorCode } from '../errorCodes'
import type { ShareItem, ShareResult } from './contracts'

let busy = false

function failure(
  code: Extract<OneErrorCode, `E_SHARE_${string}`>,
  detail: string,
): OneError {
  return oneError(code, `Share.share: ${detail}`)
}

function values(items: ShareItem[]): unknown[] {
  if (!items.length) throw failure('E_SHARE_ITEMS', 'at least one item is required')
  return items.map((item) => {
    if (item.type === 'text') {
      if (
        !NSString.initString(item.value).trimmingCharacters(
          CharacterSet.whitespacesAndNewlines,
        )
      ) {
        throw failure('E_SHARE_ITEMS', 'text cannot be empty')
      }
      return item.value
    }
    const url = NSURL.initString(item.value)
    if (
      !url ||
      (item.type === 'url'
        ? !url.scheme || url.isFileURL
        : !url.isFileURL ||
          (url.host !== null && url.host !== '' && url.host !== 'localhost') ||
          url.query !== null ||
          url.fragment !== null)
    ) {
      throw failure('E_SHARE_URL', 'the item needs an absolute URL of its declared type')
    }
    if (item.type === 'url') return url
    const file = FileManager.default.fileExistsAtPathIsDirectory(url.path ?? '')
    if (!file.$ret || file.$out.isDirectory) {
      throw failure('E_SHARE_FILE', 'the file does not exist or is a directory')
    }
    return NSURL.initString(url.standardized!)
  })
}

async function share(items: ShareItem[]): Promise<ShareResult> {
  if (busy) throw failure('E_SHARE_BUSY', 'a share sheet is already open')
  busy = true
  try {
    const activityItems = values(items)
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
      throw failure(
        'E_SHARE_PRESENTATION',
        'there is no active view controller to present from',
      )
    }
    const controller =
      await UIActivityViewController.initActivityItemsApplicationActivities(activityItems)
    const popover = await controller.popoverPresentationController
    if (popover) {
      await popover.setSourceView(view)
      const bounds = await view.bounds
      await popover.setSourceRect({
        x: bounds.x + bounds.width / 2,
        y: bounds.y + bounds.height / 2,
        width: 1,
        height: 1,
      })
    }
    return await new Promise<ShareResult>((resolve, reject) => {
      let finishing = false
      // dismiss only after uikit completes the presentation.
      let presented: () => void
      const presentation = new Promise<void>((done) => {
        presented = done
      })
      void controller
        .setCompletionWithItemsHandler((activityType, completed, _items, error) => {
          void (async () => {
            if (
              finishing ||
              (!completed &&
                activityType !== null &&
                (await controller.presentingViewController) !== null)
            )
              return
            finishing = true
            await presentation
            // settle only after dismissal, so the next share can present immediately.
            await new Promise<void>((done, failed) => {
              controller.dismiss(true, done).catch(failed)
            })
            if (error)
              reject(
                failure(
                  'E_SHARE_FAILED',
                  new NSError(error.$handle).localizedDescription,
                ),
              )
            else resolve({ completed, activityType: activityType ?? undefined })
          })().catch(reject)
        })
        .then(() => presenter.present(controller, true, () => presented()))
        .catch(reject)
    })
  } finally {
    busy = false
  }
}

export function shareNative() {
  return { share }
}
