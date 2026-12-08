import { Image } from 'react-native'
import { fontsNative } from './backend'
import { createNativeFonts } from './createNativeFonts'
import type { FontSource } from './types'

export type * from './types'

function resolveFontUri(name: string, source: FontSource): string {
  if (typeof source === 'string') {
    return source
  }
  const resolved = Image.resolveAssetSource(source)
  if (!resolved) {
    throw new Error(`Fonts.load: "${name}" is not a font asset`)
  }
  return resolved.uri
}

export const { Fonts, useFonts } = createNativeFonts(fontsNative, resolveFontUri)
