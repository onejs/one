import { rethrowNativeError } from '../nativeError'
import { createNativeService, isAndroid, isIOS } from '../serviceDriver.native'
import { AppIntents as unavailableAppIntents } from './unavailable'
import { assertActionHandler } from './validate'
import type { OneAppIntents } from '../specs/OneAppIntents.nitro'
import type { AppIntentContext, AppIntentHandler, AppIntentInvocation } from './contracts'

export type { AppIntentContext, AppIntentHandler } from './contracts'

// the limit native applies when it does not report a shorter one
const handlerTimeoutMs = 20_000

let hybrid: OneAppIntents | undefined
let removeEndListener: (() => void) | undefined
const handlers = new Map<string, (invocation: AppIntentInvocation) => void>()
// the runs a handler has not finished, by execution id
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
// the intent, app Swift cancelled it, or the deadline passed.
function watchEnds(): void {
  // a native runtime older than this JavaScript has no end events. its
  // handlers still run; their signals never abort.
  if (removeEndListener || typeof native().addEndListener !== 'function') return
  removeEndListener = native().addEndListener((executionId, reason) => {
    running.get(executionId)?.(reason === 'expired' ? 'expired' : 'cancelled')
  })
}

function defineAction(identifier: string, handler: AppIntentHandler): () => void {
  assertActionHandler(identifier, handler)
  if (handlers.has(identifier)) {
    throw new Error(`AppIntents.defineAction: ${identifier} is already defined`)
  }
  const dispatch = (invocation: AppIntentInvocation): void => {
    const controller = new AbortController()
    let settled = false
    const settle = (success: boolean, output: string): boolean => {
      if (settled) return false
      settled = true
      running.delete(invocation.executionId)
      // an older native runtime returns nothing; it took the result unless
      // the run had ended, which it has no way to say.
      return native().complete(invocation.executionId, success, output) !== false
    }
    const context: AppIntentContext = {
      id: invocation.executionId,
      identifier: invocation.identifier,
      deadline: invocation.deadline ?? Date.now() + handlerTimeoutMs,
      signal: controller.signal,
      complete(output = '') {
        if (typeof output !== 'string') {
          throw new TypeError('AppIntents invocation.complete takes a string')
        }
        return settle(true, output)
      },
      fail: (message) => settle(false, String(message)),
    }
    running.set(invocation.executionId, (reason) => {
      settled = true
      running.delete(invocation.executionId)
      context.ended = reason
      controller.abort()
    })
    Promise.resolve()
      .then(() => handler(invocation.text ?? null, context))
      .then((result) => {
        // complete or fail already answered, or the run ended without us
        if (settled) return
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
    rethrowNativeError(error)
  }
  return () => {
    if (handlers.get(identifier) !== dispatch) return
    handlers.delete(identifier)
    remove?.()
    if (handlers.size === 0) {
      removeEndListener?.()
      removeEndListener = undefined
    }
  }
}

const nativeAppIntents = Object.freeze({ defineAction })

// AppIntents is iOS only, so Android keeps the unavailable contract
export const AppIntents: typeof nativeAppIntents = isAndroid()
  ? unavailableAppIntents
  : nativeAppIntents
