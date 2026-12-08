import './navigation'
import './accessibility-info'
import './status-bar'
import './dev-settings'
import './image-loader'
import { showAndroidMenu } from '@one/runtime/android/menu'
import { instanceForTag } from '@one/runtime/native/tags'

globalThis.nativeModuleProxy.OneNativeMenuPopup = {
  async show(tag: number, items: readonly object[]) {
    const anchor = instanceForTag(tag)
    if (!anchor) throw new Error('Menu trigger has no foreground native view')
    return showAndroidMenu(anchor.node, items)
  },
}

// virtualized list cells create styles while react native's root imports them
export { default as StyleSheet } from 'react-native/Libraries/StyleSheet/StyleSheetExports'
export { default as Share } from 'react-native/Libraries/Share/Share'
export * from '../react-native/native'
