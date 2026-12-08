import type { LanguageModelGenerateOptions } from './types'

export function resolveLanguageModelRequest(
  prompt: string,
  options?: LanguageModelGenerateOptions,
) {
  if (typeof prompt !== 'string' || !prompt.trim())
    throw new TypeError('LanguageModel.generate needs a non-empty prompt')
  const instructions = options?.instructions ?? ''
  if (typeof instructions !== 'string')
    throw new TypeError('LanguageModel.generate instructions must be a string')
  return { prompt, instructions }
}
