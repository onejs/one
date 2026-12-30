import {
  LocalAuthenticationLockoutError,
  LocalAuthenticationNotEnrolledError,
  LocalAuthenticationPasscodeNotSetError,
} from '../errors'
import { rethrowNativeError } from '../nativeError'
import { localAuthenticationNative as native } from './backend'
import type { LocalAuthenticationStatus } from './contracts'

export type { LocalAuthenticationStatus }

function canEvaluatePolicy(): LocalAuthenticationStatus {
  try {
    return native().canEvaluatePolicy()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

function evaluatePolicy(reason: string): Promise<boolean> {
  return native().evaluatePolicy(reason).catch(rethrowNativeError)
}

export const LocalAuthentication = Object.freeze({
  LockoutError: LocalAuthenticationLockoutError,
  NotEnrolledError: LocalAuthenticationNotEnrolledError,
  PasscodeNotSetError: LocalAuthenticationPasscodeNotSetError,
  canEvaluatePolicy,
  evaluatePolicy,
})
