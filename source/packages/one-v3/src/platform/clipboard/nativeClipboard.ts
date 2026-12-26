import { rethrowNativeError } from '../nativeError'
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
  OneClipboard,
  ClipboardGetImageOptions as NativeImageOptions,
  ClipboardGetStringOptions as NativeGetStringOptions,
  ClipboardSetStringOptions as NativeSetStringOptions,
} from '../specs/OneClipboard.nitro'
import type {
  ClipboardContentType,
  ClipboardEvent,
  ClipboardGetImageOptions,
  ClipboardGetStringOptions,
  ClipboardImage,
  ClipboardSetStringOptions,
  ClipboardSubscription,
} from './types'

export type ClipboardDriver = Pick<
  OneClipboard,
  | 'getString'
  | 'setString'
  | 'hasString'
  | 'getImage'
  | 'setImage'
  | 'hasImage'
  | 'getUrl'
  | 'setUrl'
  | 'hasUrl'
  | 'setClipboardListener'
  | 'clearClipboardListener'
>

export function createNativeClipboard(native: () => ClipboardDriver) {
  function getString(options?: ClipboardGetStringOptions): Promise<string> {
    assertGetStringOptions(options, 'getString')
    const nativeOptions: NativeGetStringOptions = {}
    if (options?.preferredFormat !== undefined) {
      nativeOptions.preferredFormat = options.preferredFormat
    }
    return native().getString(nativeOptions).catch(rethrowNativeError)
  }

  function setString(
    text: string,
    options?: ClipboardSetStringOptions,
  ): Promise<boolean> {
    assertSetStringText(text)
    assertSetStringOptions(options, 'setString')
    const nativeOptions: NativeSetStringOptions = {}
    if (options?.inputFormat !== undefined) {
      nativeOptions.inputFormat = options.inputFormat
    }
    return native().setString(text, nativeOptions).catch(rethrowNativeError)
  }

  function hasString(): Promise<boolean> {
    return native().hasString().catch(rethrowNativeError)
  }

  function getImage(options: ClipboardGetImageOptions): Promise<ClipboardImage | null> {
    assertGetImageOptions(options)
    const nativeOptions: NativeImageOptions = { format: options.format }
    if (options.jpegQuality !== undefined) {
      nativeOptions.jpegQuality = options.jpegQuality
    }
    return native()
      .getImage(nativeOptions)
      .catch(rethrowNativeError)
      .then((result) =>
        result
          ? { data: result.data, size: { width: result.width, height: result.height } }
          : null,
      )
  }

  function setImage(base64Image: string): Promise<void> {
    const payload = clipboardImageBase64(base64Image)
    return native().setImage(payload).catch(rethrowNativeError)
  }

  function hasImage(): Promise<boolean> {
    return native().hasImage().catch(rethrowNativeError)
  }

  function getUrl(): Promise<string | null> {
    return native()
      .getUrl()
      .catch(rethrowNativeError)
      .then((url) => url ?? null)
  }

  function setUrl(url: string): Promise<void> {
    assertSetUrl(url)
    return native().setUrl(url).catch(rethrowNativeError)
  }

  function hasUrl(): Promise<boolean> {
    return native().hasUrl().catch(rethrowNativeError)
  }

  // one native listener slot fanned out to js listeners, mirroring the
  // notifications entry: installed on the first add, cleared on the last
  // remove. one entry per subscription, not per callback: subscribing the
  // same callback twice counts twice, and removing one subscription leaves
  // the other live with native observation intact.
  const listeners = new Set<{ callback: (event: ClipboardEvent) => void }>()

  function toContentType(value: string): ClipboardContentType | null {
    if (
      value === 'plain-text' ||
      value === 'image' ||
      value === 'url' ||
      value === 'html'
    ) {
      return value
    }
    return null
  }

  function addListener(listener: (event: ClipboardEvent) => void): ClipboardSubscription {
    assertListener(listener)
    if (listeners.size === 0) {
      native().setClipboardListener((contentTypes) => {
        const event: ClipboardEvent = {
          contentTypes: contentTypes.flatMap((type) => {
            const mapped = toContentType(type)
            return mapped ? [mapped] : []
          }),
        }
        listeners.forEach((entry) => entry.callback(event))
      })
    }
    const subscription = { callback: listener }
    listeners.add(subscription)
    let removed = false
    return {
      remove: () => {
        if (removed) return
        removed = true
        listeners.delete(subscription)
        if (listeners.size === 0) {
          native().clearClipboardListener()
        }
      },
    }
  }

  return Object.freeze({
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
}
