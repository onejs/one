import TextInputState from 'react-native/Libraries/Components/TextInput/TextInputState'
import LayoutAnimation from 'react-native/Libraries/LayoutAnimation/LayoutAnimation'
import { DeviceEventEmitter } from '../react-native/native-events'
import type { KeyboardEvent, KeyboardEventName } from 'react-native'

let showing: KeyboardEvent | undefined
DeviceEventEmitter.addListener('keyboardDidShow', (event: KeyboardEvent) => {
  showing = event
})
DeviceEventEmitter.addListener('keyboardDidHide', () => {
  showing = undefined
})

export default {
  addListener(event: KeyboardEventName, listener: (event: KeyboardEvent) => void) {
    return DeviceEventEmitter.addListener(event, listener)
  },
  removeAllListeners(event?: KeyboardEventName) {
    DeviceEventEmitter.removeAllListeners(event)
  },
  dismiss() {
    TextInputState.blurTextInput(TextInputState.currentlyFocusedInput())
  },
  isVisible: () => Boolean(showing),
  metrics: () => showing?.endCoordinates,
  scheduleLayoutAnimation({ duration, easing }: KeyboardEvent) {
    if (duration) {
      LayoutAnimation.configureNext({
        duration,
        update: { duration, type: LayoutAnimation.Types[easing] || 'keyboard' },
      })
    }
  },
}
