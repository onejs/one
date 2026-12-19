import { rethrowNativeError } from '../nativeError'
import { createNativeService, isAndroid, isIOS } from '../serviceDriver.native'
import { AppIntents as unavailableAppIntents } from './unavailable'
import { assertActionHandler } from './validate'
import type { OneAppIntents } from '../specs/OneAppIntents.nitro'
import type { AppIntentHandler, AppIntentInvocation } from './contracts'

export type { AppIntentContext, AppIntentHandler } from './contracts'

let hybrid: OneAppIntents | undefined
let removeEndListener: (() => void) | undefined
const handlers = new Map<string, (invocation: AppIntentInvocation) => void>()
// the runs native has not yet ended or taken a result for, by execution id
const running = new Map<string, (reason: 'cancelled' | 'expired') => void>()

function native(): OneAppIntents {
  if (!isIOS()) throw new Error('AppIntents requires an iOS native build')
  hybrid ??= createNativeService<OneAppIntents>('OneAppIntents')
  return hybrid
}

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error)
}

// native reports a run that ended without its handler: the system cancelled
// the intent, app Swift cancelled it, or the deadline passed. the report
// stays wired while any handler is defined or any run is open.
function watchEnds(): void {
  removeEndListener ??= native().addEndListener((executionId, reason) => {
    running.get(executionId)?.(reason === 'expired' ? 'expired' : 'cancelled')
  })
}

function releaseEnds(): void {
  if (handlers.size || running.size) return
  removeEndListener?.()
  removeEndListener = undefined
}

function defineAction(identifier: string, handler: AppIntentHandler): () => void {
  assertActionHandler(identifier, handler)
  if (handlers.has(identifier)) {
    throw new Error(`AppIntents.defineAction: ${identifier} is already defined`)
  }
  const dispatch = ({ executionId, text, deadline }: AppIntentInvocation): void => {
    const controller = new AbortController()
    const close = () => {
      running.delete(executionId)
      releaseEnds()
    }
    running.set(executionId, (reason) => {
      close()
      controller.abort(reason)
    })
    // a result native refuses belongs to a run it already ended, whose end
    // report is on its way and aborts the signal
    const settle = (success: boolean, output: string) => {
      if (running.has(executionId) && native().complete(executionId, success, output))
        close()
    }
    Promise.resolve()
      .then(() => handler(text ?? null, { deadline, signal: controller.signal }))
      .then((result) => {
        if (typeof result !== 'string') {
          throw new TypeError('AppIntents action handler must return a string')
        }
        settle(true, result)
      })
      .catch((error: unknown) => {
        settle(false, errorMessage(error))
      })
  }
  handlers.set(identifier, dispatch)
  let remove: (() => void) | undefined
  try {
    watchEnds()
    // subscription is future-only; this explicit pull claims cold requests.
    remove = native().addInvocationListener(identifier, dispatch)
    for (const invocation of native().claimPending(identifier)) dispatch(invocation)
  } catch (error) {
    remove?.()
    handlers.delete(identifier)
    releaseEnds()
    rethrowNativeError(error)
  }
  return () => {
    if (handlers.get(identifier) !== dispatch) return
    handlers.delete(identifier)
    remove?.()
    releaseEnds()
  }
}

const nativeAppIntents = Object.freeze({ defineAction })

// AppIntents is iOS only, so Android keeps the unavailable contract
export const AppIntents: typeof nativeAppIntents = isAndroid()
  ? unavailableAppIntents
  : nativeAppIntents
