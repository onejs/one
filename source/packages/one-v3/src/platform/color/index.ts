// adapted from expo-router (MIT license) - https://github.com/expo/expo
import { androidColor, iosColor } from './unavailableColors'

export * from './android.dynamic.types'
export * from './android.material.types'
export * from './ios.types'

export const Color = {
  get ios() {
    return iosColor
  },
  get android() {
    return androidColor
  },
}
