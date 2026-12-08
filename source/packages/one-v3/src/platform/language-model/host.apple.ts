import { resolveLanguageModelRequest } from './validate'
import type { LanguageModelApi, LanguageModelAvailability } from './types'

type Unavailable = Extract<LanguageModelAvailability, { available: false }>

declare global {
  function __peachCall(op: 'languageModelStatus'): 'available' | Unavailable['reason']
  function __peachCall(
    op: 'languageModelGenerate',
    prompt: string,
    instructions: string,
  ): Promise<string>
}

export const LanguageModel = Object.freeze<LanguageModelApi>({
  async getAvailability() {
    const status = __peachCall('languageModelStatus')
    return status === 'available'
      ? { available: true }
      : { available: false, reason: status }
  },
  async generate(prompt, options) {
    const request = resolveLanguageModelRequest(prompt, options)
    return __peachCall('languageModelGenerate', request.prompt, request.instructions)
  },
})
