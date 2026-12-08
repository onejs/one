import { callAndroidService } from '../androidService'
import { createDeviceSpeechSynthesis } from './device'

declare global {
  function __peachCall(
    op: 'androidSpeechCapability',
    capability: 'maxInputLength',
  ): number
}

export const SpeechSynthesis = createDeviceSpeechSynthesis(
  callAndroidService,
  () => __peachCall('androidSpeechCapability', 'maxInputLength'),
  false,
)
