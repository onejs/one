import type {
  MotionSensor,
  MotionAvailability,
  MotionVector,
  MotionReading,
} from '../motion/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneMotion extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  getAvailability(): MotionAvailability
  addListener(
    sensor: MotionSensor,
    intervalMs: number,
    onReading: (reading: MotionReading) => void,
    onError: (code: string, message: string) => void,
  ): () => void
}
