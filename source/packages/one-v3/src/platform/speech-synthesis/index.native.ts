import { createNativeService, hasNativeService } from '../serviceDriver.native'
import { createNativeSpeechSynthesis } from './createNativeSpeechSynthesis'
import type { OneSpeechSynthesis } from '../specs/OneSpeechSynthesis.nitro'

export type * from './types'

let hybrid: OneSpeechSynthesis | undefined

function native(): OneSpeechSynthesis {
  return (hybrid ??= createNativeService<OneSpeechSynthesis>('OneSpeechSynthesis'))
}

export const SpeechSynthesis = createNativeSpeechSynthesis(native, () =>
  hasNativeService('OneSpeechSynthesis') ? native().maxInputLength : 0,
)
