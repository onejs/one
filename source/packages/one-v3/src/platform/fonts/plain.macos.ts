import { fontsNative } from './backend.macos'
import { createNativeFonts } from './createNativeFonts'

export const { Fonts, useFonts } = createNativeFonts(fontsNative, (name, source) => {
  if (typeof source !== 'string')
    throw new Error(`Fonts.load: "${name}" is not a font asset`)
  return source
})
