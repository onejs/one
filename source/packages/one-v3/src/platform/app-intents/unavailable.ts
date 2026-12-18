import { assertActionHandler } from './validate'
import type { AppIntentHandler } from './contracts'

export type { AppIntentContext, AppIntentHandler } from './contracts'

function defineAction(identifier: string, handler: AppIntentHandler): () => void {
  assertActionHandler(identifier, handler)
  return () => {}
}

export const AppIntents = Object.freeze({ defineAction })
