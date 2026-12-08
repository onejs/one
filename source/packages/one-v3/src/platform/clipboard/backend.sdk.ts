import { CGImage } from 'one/ios/CoreGraphics/CGImage'
import { Data } from 'one/ios/Foundation/Data'
import { NotificationCenter } from 'one/ios/Foundation/NotificationCenter'
import { NSData } from 'one/ios/Foundation/NSData'
import { NSString } from 'one/ios/Foundation/NSString'
import { NSUTF8StringEncoding } from 'one/ios/Foundation/NSUTF8StringEncoding'
import { URL } from 'one/ios/Foundation/URL'
import { UIImage } from 'one/ios/UIKit/UIImage'
import { UIPasteboard } from 'one/ios/UIKit/UIPasteboard'
import type { OneClipboard } from '../specs/OneClipboard.nitro'
import type { ClipboardSnapshot } from '@one/runtime/web/dom-clipboard'
import type { SDKHandle } from 'one/ios-runtime'
import type { HybridObject } from 'react-native-nitro-modules'

const htmlType = 'public.html'
const textType = 'public.utf8-plain-text'
const pngType = 'public.png'
const formats = new Map([
  ['text/plain', textType],
  ['text/html', htmlType],
  ['image/png', pngType],
])

let listener: ((types: string[]) => void) | undefined
let observer: SDKHandle | undefined

function contentTypes(): string[] {
  const board = UIPasteboard.general
  const types: string[] = []
  if (board.hasStrings) types.push('plain-text')
  if (board.dataForPasteboardType(htmlType) !== null) types.push('html')
  if (board.hasImages) types.push('image')
  if (board.hasURLs) types.push('url')
  return types
}

function clearClipboardListener(): void {
  listener = undefined
  if (observer) {
    NotificationCenter.default.removeObserver(observer)
    observer = undefined
  }
}

const backend = {
  async getString(options) {
    const board = UIPasteboard.general
    if (options.preferredFormat === 'html') {
      const data = board.dataForPasteboardType(htmlType)
      const html = data ? NSString.initDataEncoding(data, NSUTF8StringEncoding) : null
      if (html) return html.description
    }
    return board.string ?? ''
  },
  async setString(text, options) {
    const board = UIPasteboard.general
    const data =
      options.inputFormat === 'html'
        ? NSString.initString(text).dataUsing(NSUTF8StringEncoding)
        : null
    if (data) {
      board.items = [{ [htmlType]: NSData.initData(data), [textType]: text }]
    } else {
      board.string = text
    }
    return true
  },
  async hasString() {
    return UIPasteboard.general.hasStrings
  },
  async getImage(options) {
    const image = UIPasteboard.general.image
    if (!image) return undefined
    const nativeCGImage = image.cgImage
    const cgImage = nativeCGImage ? new CGImage(nativeCGImage.$handle) : null
    const width = cgImage ? cgImage.width : Math.trunc(image.size.width)
    const height = cgImage ? cgImage.height : Math.trunc(image.size.height)
    const jpeg = options.format === 'jpeg'
    const data = jpeg ? image.jpegData(options.jpegQuality ?? 1) : image.pngData()
    if (!data) return undefined
    return {
      data: `data:image/${jpeg ? 'jpeg' : 'png'};base64,${NSData.initData(data).base64EncodedString()}`,
      width,
      height,
    }
  },
  async setImage(base64Image) {
    const comma = base64Image.indexOf(',')
    const payload =
      base64Image.startsWith('data:') && comma !== -1
        ? base64Image.slice(comma + 1)
        : base64Image
    const encoded = NSString.initString(payload).dataUsing(NSUTF8StringEncoding)
    const data = encoded
      ? Data.initBase64EncodedOptions(encoded, ['ignoreUnknownCharacters'])
      : null
    const image = data ? UIImage.initData(data) : null
    if (!image) {
      throw Object.assign(new Error('Clipboard.setImage: not decodable image data'), {
        code: 'E_CLIPBOARD_SET',
      })
    }
    UIPasteboard.general.image = image
  },
  async hasImage() {
    return UIPasteboard.general.hasImages
  },
  async getUrl() {
    return UIPasteboard.general.url ?? undefined
  },
  async setUrl(url) {
    const parsed = URL.initString(url)
    if (parsed) UIPasteboard.general.url = parsed
    else UIPasteboard.general.string = url
  },
  async hasUrl() {
    return UIPasteboard.general.hasURLs
  },
  setClipboardListener(next) {
    clearClipboardListener()
    listener = next
    observer = NotificationCenter.default.addObserver(
      UIPasteboard.changedNotification,
      null,
      null,
      () => listener?.(contentTypes()),
    )
  },
  clearClipboardListener,
} satisfies Omit<OneClipboard, keyof HybridObject<{}>>

export function clipboardNative() {
  return backend
}

export const domPasteboard = {
  async readText() {
    const board = UIPasteboard.general
    if (!board.hasStrings) return ''
    const text = board.string
    if (text === null || text === undefined)
      throw new DOMException('Pasteboard access was denied.', 'NotAllowedError')
    return text
  },
  async writeText(text: string) {
    await backend.setString(text, {})
  },
  async readItems() {
    const board = UIPasteboard.general
    const typesByItem = board.typesForItemSet() ?? []
    const snapshots: ClipboardSnapshot[] = typesByItem.map(() => ({}))
    for (const [mime, type] of formats) {
      if (!typesByItem.some((types) => types.includes(type))) continue
      const data = board.dataForPasteboardTypeInItemSet(type) ?? []
      let offset = 0
      for (const [index, types] of typesByItem.entries()) {
        if (!types.includes(type)) continue
        const value = data[offset++]
        if (value) snapshots[index]![mime] = new Blob([value], { type: mime })
      }
    }
    const items = snapshots.filter((snapshot) => Object.keys(snapshot).length)
    if (items.length) return items
    if (board.hasStrings)
      return [
        {
          'text/plain': new Blob([await domPasteboard.readText()], {
            type: 'text/plain',
          }),
        },
      ]
    if (
      typesByItem.some((types) =>
        types.some((type) => [...formats.values()].includes(type)),
      )
    )
      throw new DOMException('Pasteboard access was denied.', 'NotAllowedError')
    return []
  },
  async writeItems(items: ClipboardSnapshot[]) {
    UIPasteboard.general.items = await Promise.all(
      items.map(async (item) => {
        const entries = await Promise.all(
          Object.entries(item).map(async ([mime, data]) => [
            formats.get(mime)!,
            NSData.initData(await data.arrayBuffer()),
          ]),
        )
        return Object.fromEntries(entries)
      }),
    )
  },
}
