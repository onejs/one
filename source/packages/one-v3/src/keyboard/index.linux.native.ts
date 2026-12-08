import { Keyboard } from 'react-native'
import { KeyboardController as geometry } from './index.web'

export * from './index.web'

export const KeyboardController = {
  ...geometry,
  async dismiss() {
    Keyboard.dismiss()
  },
}
