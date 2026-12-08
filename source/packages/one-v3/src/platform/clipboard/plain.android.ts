import { callAndroidService } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { createNativeClipboard, type ClipboardDriver } from './nativeClipboard'
import type { ClipboardImageResult } from '../specs/OneClipboard.nitro'

export type * from './types'

let stopListening: (() => void) | undefined

function call<Result>(method: string, options?: object): Promise<Result> {
  return callAndroidService('Clipboard', method, options)
}

const driver: ClipboardDriver = {
  getString: (options) => call('getString', options),
  setString: (text, options) => call('setString', { ...options, text }),
  hasString: () => call('hasString'),
  getImage: (options) =>
    call<ClipboardImageResult | null>('getImage', options).then(
      (image) => image ?? undefined,
    ),
  setImage: (data) => call('setImage', { data }),
  hasImage: () => call('hasImage'),
  getUrl: async () => undefined,
  setUrl: async () => {},
  hasUrl: async () => false,
  setClipboardListener(listener) {
    stopListening = listenToDeviceService(
      'Clipboard',
      (event): event is string[] =>
        Array.isArray(event) && event.every((type) => typeof type === 'string'),
      listener,
    )
    void call('listen')
  },
  clearClipboardListener() {
    stopListening?.()
    stopListening = undefined
    void call('unlisten')
  },
}

export const Clipboard = createNativeClipboard(() => driver)
