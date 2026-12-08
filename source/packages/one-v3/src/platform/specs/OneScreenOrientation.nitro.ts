import type {
  ScreenOrientationValue,
  ScreenOrientationLock,
} from '../screen-orientation/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneScreenOrientation extends HybridObject<{
  ios: 'swift'
  android: 'kotlin'
}> {
  getOrientation(): Promise<ScreenOrientationValue>
  lock(orientation: ScreenOrientationLock): Promise<ScreenOrientationValue>
  unlock(): Promise<ScreenOrientationValue>
  addChangeListener(onChange: (orientation: ScreenOrientationValue) => void): () => void
}
