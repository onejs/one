import { speechSynthesisNative } from './backend.macos'
import { createNativeSpeechSynthesis } from './createNativeSpeechSynthesis'

export type * from './types'

export const SpeechSynthesis = createNativeSpeechSynthesis(
  speechSynthesisNative,
  () => Number.MAX_VALUE,
)
