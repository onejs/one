import type { LanguageModelApi } from './types'

export type * from './types'

export const LanguageModel = Object.freeze<LanguageModelApi>({
  async getAvailability() {
    return { available: false, reason: 'unsupported' }
  },
  async generate() {
    throw new Error('LanguageModel.generate needs a supported on-device model')
  },
})
