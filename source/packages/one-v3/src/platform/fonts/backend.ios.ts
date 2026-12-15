import { digestFontCacheUrl } from './cacheDigest'
import type { fontsNative as Sdk } from './backend.sdk'

let backend: ReturnType<typeof Sdk> | undefined

// the sdk backend evaluates its framework bindings on load, so it loads on first
// use. the host's text engine caches faces apart from CoreText, so each
// registration is forwarded for text that already missed the face.
export const fontsNative = (): ReturnType<typeof Sdk> =>
  (backend ??= require('./backend.sdk').fontsNative(
    digestFontCacheUrl,
    async (name, uri) => {
      await __peachCall('fontRegistered', name, uri)
    },
  ))
