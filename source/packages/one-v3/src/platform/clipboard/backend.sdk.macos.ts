import {
  NSBitmapImageRep,
  NSImage,
  NSPasteboard,
  NSPasteboard_PasteboardType,
} from 'one/macos/AppKit'
import { Data, NSData } from 'one/macos/Foundation'
import type { ClipboardDriver } from './nativeClipboard'

const imageTypes = ['public.image']
const { string: textType, html, png, URL: urlType, fileURL } = NSPasteboard_PasteboardType

let timer: ReturnType<typeof setInterval> | undefined

function contentTypes(board: NSPasteboard): string[] {
  const types = board.types ?? []
  const contents: string[] = []
  if (types.includes(textType)) contents.push('plain-text')
  if (types.includes(html)) contents.push('html')
  if (board.canReadItem(imageTypes)) contents.push('image')
  if (types.includes(urlType) || types.includes(fileURL)) contents.push('url')
  return contents
}

const backend: ClipboardDriver = {
  async getString(options) {
    const board = NSPasteboard.general
    return (
      (options.preferredFormat === 'html' ? board.string(html) : null) ??
      board.string(textType) ??
      ''
    )
  },
  async setString(text, options) {
    const board = NSPasteboard.general
    board.clearContents()
    const written = board.setString(text, textType)
    return options.inputFormat === 'html'
      ? board.setString(text, html) && written
      : written
  },
  async hasString() {
    return NSPasteboard.general.types?.includes(textType) ?? false
  },
  async getImage(options) {
    const tiff = NSImage.initPasteboard(NSPasteboard.general)?.tiffRepresentation
    const bitmap = tiff && NSBitmapImageRep.initData(tiff)
    if (!bitmap) return undefined
    const jpeg = options.format === 'jpeg'
    const data = bitmap.representation(
      jpeg ? 'jpeg' : 'png',
      new Map(jpeg ? [['compressionFactor', options.jpegQuality ?? 1]] : []),
    )
    if (!data) return undefined
    return {
      data: `data:image/${jpeg ? 'jpeg' : 'png'};base64,${NSData.initData(data).base64EncodedString()}`,
      width: bitmap.pixelsWide,
      height: bitmap.pixelsHigh,
    }
  },
  async setImage(base64Image) {
    const payload = base64Image.replace(/^data:[^,]*,/, '')
    const bytes = new TextEncoder().encode(payload)
    const data = Data.initBase64EncodedOptions(bytes.buffer, ['ignoreUnknownCharacters'])
    const bitmap = data && NSBitmapImageRep.initData(data)
    const image = bitmap && bitmap.representation('png', new Map())
    if (!image) throw new Error('Clipboard.setImage: invalid image data')
    const board = NSPasteboard.general
    board.clearContents()
    if (!board.setData(image, png)) throw new Error('Clipboard.setImage: write failed')
  },
  async hasImage() {
    return NSPasteboard.general.canReadItem(imageTypes)
  },
  async getUrl() {
    const board = NSPasteboard.general
    return board.string(urlType) ?? board.string(fileURL) ?? undefined
  },
  async setUrl(url) {
    const board = NSPasteboard.general
    board.clearContents()
    if (!board.setString(url, urlType)) throw new Error('Clipboard.setUrl: write failed')
  },
  async hasUrl() {
    const types = NSPasteboard.general.types
    return types?.some((type) => type === urlType || type === fileURL) ?? false
  },
  setClipboardListener(listener) {
    backend.clearClipboardListener()
    const board = NSPasteboard.general
    let count = board.changeCount
    // appkit exposes a change count for the shared pasteboard.
    timer = setInterval(() => {
      const next = board.changeCount
      if (count === next) return
      count = next
      listener(contentTypes(board))
    }, 500)
  },
  clearClipboardListener() {
    clearInterval(timer)
    timer = undefined
  },
}

export function clipboardNative() {
  return backend
}
