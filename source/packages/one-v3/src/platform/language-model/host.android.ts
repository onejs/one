import { callAndroidService } from '../androidService'
import { resolveLanguageModelRequest } from './validate'
import type { LanguageModelApi } from './types'

export const LanguageModel = Object.freeze<LanguageModelApi>({
  getAvailability: () => callAndroidService('LanguageModel', 'getAvailability'),
  async generate(prompt, options) {
    return callAndroidService(
      'LanguageModel',
      'generate',
      resolveLanguageModelRequest(prompt, options),
    )
  },
})
