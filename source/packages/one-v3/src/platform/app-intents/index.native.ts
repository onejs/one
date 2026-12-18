import { rethrowNativeError } from '../nativeError'
import { createNativeService, isAndroid, isIOS } from '../serviceDriver.native'
import { AppIntents as unavailableAppIntents } from './unavailable'
import { assertActionHandler } from './validate'
import type { OneAppIntents } from '../specs/OneAppIntents.nitro'
import type { AppIntentInvocation } from './contracts'

export type AppIntentHandler = (text: string | null) => string | Promise<string>

let hybrid: OneAppIntents | undefined
const handlers = new Map<string, (invocation: AppIntentInvocation) => void>()

function native(): OneAppIntents {
  if (!isIOS()) throw new Error('AppIntents requires an iOS native build')
  hybrid ??= createNativeService<OneAppIntents>('OneAppIntents')
  return hybrid
}

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error)
}

function defineAction(identifier: string, handler: AppIntentHandler): () => void {
  assertActionHandler(identifier, handler)
  if (handlers.has(identifier)) {
    throw new Error(`AppIntents.defineAction: ${identifier} is already defined`)
  }
  const dispatch = (invocation: AppIntentInvocation): void => {
    Promise.resolve()
      .then(() => handler(invocation.text ?? null))
      .then((result) => {
        if (typeof result !== 'string') {
          throw new TypeError('AppIntents action handler must return a string')
        }
        native().complete(invocation.executionId, true, result)
      })
      .catch((error: unknown) => {
        native().complete(invocation.executionId, false, errorMessage(error))
      })
  }
  handlers.set(identifier, dispatch)
  let remove: (() => void) | undefined
  try {
    // subscription is future-only; this explicit pull claims cold requests.
    remove = native().addInvocationListener(identifier, dispatch)
    for (const invocation of native().claimPending(identifier)) dispatch(invocation)
  } catch (error) {
    remove?.()
    handlers.delete(identifier)
    rethrowNativeError(error)
  }
  return () => {
    if (handlers.get(identifier) !== dispatch) return
    handlers.delete(identifier)
    remove?.()
  }
}

const nativeAppIntents = Object.freeze({ defineAction })

// AppIntents is iOS only, so Android keeps the unavailable contract
export const AppIntents: typeof nativeAppIntents = isAndroid()
  ? unavailableAppIntents
  : nativeAppIntents
