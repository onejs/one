import { callAndroidService } from '../androidService'
import { createDeviceSpeech } from './device'

declare global {
  function __peachCall(op: 'androidSpeechCapability', capability: 'recognition'): boolean
}

export const Speech = createDeviceSpeech(callAndroidService, () =>
  __peachCall('androidSpeechCapability', 'recognition'),
)
