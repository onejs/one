import { digestFontCacheUrl } from './cacheDigest'
import { createNativeFonts } from './createNativeFonts'
import type { fontsNative as Sdk } from './backend.sdk'

let backend: ReturnType<typeof Sdk> | undefined

export const { Fonts, useFonts } = createNativeFonts(
  () =>
    (backend ??= require('./backend.sdk').fontsNative(
      digestFontCacheUrl,
      async (name, uri) => {
        await __peachCall('fontRegistered', name, uri)
      },
    )),
  (name, source) => {
    if (typeof source !== 'string') {
      throw new Error(`Fonts.load: "${name}" is not a font asset`)
    }
    return source
  },
)
