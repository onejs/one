import { NitroModules } from 'react-native-nitro-modules'
import type { OneFonts } from '../specs/OneFonts.nitro'

let hybrid: OneFonts | undefined
let pending = Promise.resolve()

const fonts = {
  load(name: string, uri: string) {
    // react native's custom Typeface registry is shared by the native loader.
    const registration = pending.then(async () => {
      const module = (hybrid ??= NitroModules.createHybridObject<OneFonts>('OneFonts'))
      if (module.isLoaded(name)) return
      await module.load(name, uri)
      __peachCall('fontRegistered', name)
    })
    pending = registration.catch(() => {})
    return registration
  },
  isLoaded(name: string) {
    return (hybrid ??= NitroModules.createHybridObject<OneFonts>('OneFonts')).isLoaded(
      name,
    )
  },
}

export function fontsNative() {
  return fonts
}
