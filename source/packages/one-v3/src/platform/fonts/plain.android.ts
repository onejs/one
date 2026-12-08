import { callAndroidService } from '../androidService'
import { createNativeFonts } from './createNativeFonts'

declare global {
  function __peachCall(op: 'androidFontLoaded', name: string): boolean
}

const backend = {
  async load(name: string, uri: string) {
    if (await callAndroidService<boolean>('Fonts', 'load', { name, uri })) {
      __peachCall('fontRegistered', name)
    }
  },
  isLoaded(name: string) {
    return __peachCall('androidFontLoaded', name)
  },
}

export const { Fonts, useFonts } = createNativeFonts(
  () => backend,
  (name, source) => {
    if (typeof source !== 'string') {
      throw new Error(`Fonts.load: "${name}" is not a font asset`)
    }
    return source
  },
)
