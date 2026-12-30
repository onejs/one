import { NSApplication, NSSharingServicePicker } from 'one/macos/AppKit'
import { FileManager, NSError, NSURL, NSUserCancelledError } from 'one/macos/Foundation'
import { oneError, type OneError } from '../errors'
import type { OneErrorCode } from '../errorCodes'
import type { ShareItem, ShareResult } from './contracts'
import type { NSSharingService } from 'one/macos/AppKit'

let busy = false

function failure(
  code: Extract<OneErrorCode, `E_SHARE_${string}`>,
  detail: string,
): OneError {
  return oneError(code, `Share.share: ${detail}`)
}

function itemsForPicker(items: ShareItem[]) {
  if (!items.length) throw failure('E_SHARE_ITEMS', 'at least one item is required')
  return items.map(({ type, value }) => {
    if (type === 'text') {
      if (!value.trim()) throw failure('E_SHARE_ITEMS', 'text cannot be empty')
      return value
    }
    if (type !== 'url' && type !== 'file')
      throw failure('E_SHARE_ITEMS', 'invalid item type')
    const url = NSURL.initString(value)
    if (!url?.scheme || url.isFileURL !== (type === 'file')) {
      throw failure('E_SHARE_URL', 'the item needs an absolute URL of its declared type')
    }
    if (type === 'file') {
      if (
        (url.host && url.host !== 'localhost') ||
        url.query !== null ||
        url.fragment !== null
      )
        throw failure('E_SHARE_URL', 'a local file URL is required')
      const file = FileManager.default.fileExistsAtPathIsDirectory(url.path ?? '')
      if (!file.$ret || file.$out.isDirectory)
        throw failure('E_SHARE_FILE', 'the file does not exist or is a directory')
    }
    return url
  })
}

async function share(items: ShareItem[]): Promise<ShareResult> {
  if (busy) throw failure('E_SHARE_BUSY', 'a share sheet is already open')
  busy = true
  try {
    const values = itemsForPicker(items)
    const app = await NSApplication.shared
    const view = await (await app.keyWindow)?.contentView
    if (!view) throw failure('E_SHARE_PRESENTATION', 'there is no active window')
    const bounds = await view.bounds
    const picker = NSSharingServicePicker.init(values)
    let selected: NSSharingService | undefined
    try {
      return await new Promise<ShareResult>((resolve, reject) => {
        picker.delegate = {
          sharingServicePickerDidChoose(_picker, service) {
            if (!service) {
              resolve({ completed: false })
              return
            }
            selected = service
            service.delegate = {
              sharingServiceDidShareItems: () => resolve({ completed: true }),
              sharingServiceDidFailToShareItemsError(_service, _items, error) {
                const native = new NSError(error.$handle)
                if (
                  native.domain === 'NSCocoaErrorDomain' &&
                  native.code === NSUserCancelledError
                )
                  resolve({ completed: false })
                else reject(failure('E_SHARE_FAILED', native.localizedDescription))
              },
            }
          },
        }
        picker.show(
          {
            x: bounds.x + bounds.width / 2,
            y: bounds.y + bounds.height / 2,
            width: 1,
            height: 1,
          },
          view,
          'maxY',
        )
      })
    } finally {
      picker.delegate = null
      if (selected) selected.delegate = null
    }
  } finally {
    busy = false
  }
}

export function shareNative() {
  return { share }
}
