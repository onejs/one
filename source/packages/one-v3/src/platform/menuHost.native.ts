import { Platform, View } from 'react-native'

export { default as MenuHost } from './specs/OneNativeMenuNativeComponent.native'
export { View as MenuSlot }

export function menuSystemVersion() {
  return Number.parseFloat(String(Platform.Version))
}
