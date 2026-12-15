import { fontsNative } from './backend.ios'
import { createNativeFonts } from './createNativeFonts'

export type * from './types'

export const { Fonts, useFonts } = createNativeFonts(fontsNative, (name, source) => {
  if (typeof source !== 'string') {
    throw new Error(`Fonts.load: "${name}" is not a font asset`)
  }
  return source
})
