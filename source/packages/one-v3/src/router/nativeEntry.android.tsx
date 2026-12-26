import { NativeViews } from '@one/runtime/react-native/native-views'
import { BackHandler, DeviceEventEmitter } from 'react-native'
import { startAndroidApp } from './androidEntry'
import { Root } from './nativeRoot.android'
import { connectSystemBack } from './systemBack'
import type { Navigation } from './navigation'

// react native asks the newest listener first, so the router's own is added before any of the app's.
// it keeps one entry per handler
const appBack = { handlers: new Set<unknown>(), changed() {}, router: () => false }
BackHandler.addEventListener('hardwareBackPress', () => appBack.router())
const addBackListener = BackHandler.addEventListener
BackHandler.addEventListener = (name, handler) => {
  const subscription = addBackListener(name, handler)
  appBack.handlers.add(handler)
  appBack.changed()
  return {
    remove() {
      subscription.remove()
      appBack.handlers.delete(handler)
      appBack.changed()
    },
  }
}

function connectBack(navigation: Navigation) {
  const back = connectSystemBack(navigation, {
    listening: () => appBack.handlers.size > 0,
    press: () => DeviceEventEmitter.emit('hardwareBackPress'),
  })
  appBack.router = back.press
  appBack.changed = back.changed
  return () => {
    appBack.changed = () => {}
    appBack.router = () => false
    back.remove()
  }
}

export function createApp(options: Parameters<typeof startAndroidApp>[0]) {
  return startAndroidApp(
    options,
    Root,
    (app) => <NativeViews>{app}</NativeViews>,
    false,
    connectBack,
  )
}
