import {
  assertGetImageOptions,
  assertGetStringOptions,
  assertListener,
  assertSetStringOptions,
  assertSetStringText,
  assertSetUrl,
  clipboardImageBase64,
} from './validate'
import type {
  ClipboardEvent,
  ClipboardGetImageOptions,
  ClipboardGetStringOptions,
  ClipboardImage,
  ClipboardSetStringOptions,
  ClipboardSubscription,
} from './types'

export type * from './types'

// web entry. same signatures as the native entry: the published
// declarations are built from this file and serve both platforms. url
// methods are ios-only in expo, so on web they resolve the empty value;
// the change listener is a no-op on web, like expo.
function webClipboard(): Clipboard | undefined {
  if (typeof navigator === 'undefined') return undefined
  return navigator.clipboard ?? undefined
}

function getString(options?: ClipboardGetStringOptions): Promise<string> {
  assertGetStringOptions(options, 'getString')
  return readString(options)
}

async function readString(options?: ClipboardGetStringOptions): Promise<string> {
  const clipboard = webClipboard()
  if (!clipboard) return ''
  if (options?.preferredFormat === 'html' && typeof clipboard.read === 'function') {
    try {
      for (const item of await clipboard.read()) {
        if (item.types.includes('text/html')) {
          const blob = await item.getType('text/html')
          return await blob.text()
        }
      }
    } catch {
      return readPlainText(clipboard)
    }
  }
  return readPlainText(clipboard)
}

async function readPlainText(clipboard: Clipboard): Promise<string> {
  if (!clipboard.readText) return ''
  try {
    return await clipboard.readText()
  } catch {
    return ''
  }
}

function setString(text: string, options?: ClipboardSetStringOptions): Promise<boolean> {
  assertSetStringText(text)
  assertSetStringOptions(options, 'setString')
  return writeText(text, options?.inputFormat === 'html')
}

async function writeText(text: string, html: boolean): Promise<boolean> {
  const clipboard = webClipboard()
  if (!clipboard) return false
  if (
    html &&
    typeof clipboard.write === 'function' &&
    typeof ClipboardItem !== 'undefined'
  ) {
    try {
      await clipboard.write([
        new ClipboardItem({
          'text/html': new Blob([text], { type: 'text/html' }),
          'text/plain': new Blob([text], { type: 'text/plain' }),
        }),
      ])
      return true
    } catch {
      return writePlainText(clipboard, text)
    }
  }
  return writePlainText(clipboard, text)
}

async function writePlainText(clipboard: Clipboard, text: string): Promise<boolean> {
  if (!clipboard.writeText) return false
  try {
    await clipboard.writeText(text)
    return true
  } catch {
    return false
  }
}

async function hasString(): Promise<boolean> {
  return (await getString()).length > 0
}

function drawBitmap(bitmap: ImageBitmap) {
  try {
    const canvas = document.createElement('canvas')
    canvas.width = bitmap.width
    canvas.height = bitmap.height
    const context = canvas.getContext('2d')
    if (!context) throw new Error('Clipboard: canvas is unavailable')
    context.drawImage(bitmap, 0, 0)
    return canvas
  } finally {
    bitmap.close()
  }
}

async function encodePng(image: Blob) {
  const canvas = drawBitmap(await createImageBitmap(image))
  const png = await new Promise<Blob | null>((resolve) =>
    canvas.toBlob(resolve, 'image/png'),
  )
  if (!png) throw new Error('Clipboard: PNG encoding failed')
  return png
}

async function convertImage(
  blob: Blob,
  format: 'png' | 'jpeg',
  jpegQuality: number,
): Promise<ClipboardImage | null> {
  try {
    const bitmap = await createImageBitmap(blob)
    const size = { width: bitmap.width, height: bitmap.height }
    const mime = format === 'jpeg' ? 'image/jpeg' : 'image/png'
    if (blob.type === mime) {
      bitmap.close()
      return new Promise((resolve) => {
        const reader = new FileReader()
        reader.onloadend = () => {
          const data = reader.result
          resolve(typeof data === 'string' ? { data, size } : null)
        }
        reader.readAsDataURL(blob)
      })
    }
    return { data: drawBitmap(bitmap).toDataURL(mime, jpegQuality), size }
  } catch {
    return null
  }
}

function getImage(options: ClipboardGetImageOptions): Promise<ClipboardImage | null> {
  assertGetImageOptions(options)
  return readImage(options)
}

async function readImage(
  options: ClipboardGetImageOptions,
): Promise<ClipboardImage | null> {
  const clipboard = webClipboard()
  if (!clipboard || typeof clipboard.read !== 'function') return null
  try {
    for (const item of await clipboard.read()) {
      const type = item.types.find((entry) => entry.startsWith('image/'))
      if (!type) continue
      const blob = await item.getType(type)
      const converted = await convertImage(blob, options.format, options.jpegQuality ?? 1)
      if (converted) return converted
    }
  } catch {
    return null
  }
  return null
}

function setImage(base64Image: string): Promise<void> {
  return writeImage(clipboardImageBase64(base64Image))
}

async function writeImage(base64Image: string): Promise<void> {
  const clipboard = webClipboard()
  if (
    !clipboard ||
    typeof clipboard.write !== 'function' ||
    typeof ClipboardItem === 'undefined'
  ) {
    return
  }
  try {
    const binary = atob(base64Image)
    if (!binary.length) return
    const bytes = new Uint8Array(binary.length)
    for (let i = 0; i < bytes.length; i++) bytes[i] = binary.charCodeAt(i)
    const jpeg = bytes[0] === 0xff && bytes[1] === 0xd8 && bytes[2] === 0xff
    const image = new Blob([bytes], { type: jpeg ? 'image/jpeg' : 'image/png' })
    // write during the gesture. a refusal can leave the conversion promise unread.
    const png = jpeg ? encodePng(image) : image
    if (png instanceof Promise) void png.catch(() => {})
    await clipboard.write([new ClipboardItem({ 'image/png': png })])
  } catch {
    return
  }
}

async function hasImage(): Promise<boolean> {
  const clipboard = webClipboard()
  if (!clipboard || typeof clipboard.read !== 'function') return false
  try {
    for (const item of await clipboard.read()) {
      if (item.types.some((entry) => entry.startsWith('image/'))) return true
    }
  } catch {
    return false
  }
  return false
}

function getUrl(): Promise<string | null> {
  return Promise.resolve(null)
}

function setUrl(url: string): Promise<void> {
  assertSetUrl(url)
  return Promise.resolve()
}

async function hasUrl(): Promise<boolean> {
  return false
}

const inert: ClipboardSubscription = { remove: () => {} }

function addListener(_listener: (event: ClipboardEvent) => void): ClipboardSubscription {
  assertListener(_listener)
  return inert
}

export const Clipboard = Object.freeze({
  getString,
  setString,
  hasString,
  getImage,
  setImage,
  hasImage,
  getUrl,
  setUrl,
  hasUrl,
  addListener,
})
