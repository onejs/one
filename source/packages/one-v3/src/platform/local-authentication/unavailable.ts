import {
  LocalAuthenticationLockoutError,
  LocalAuthenticationNotEnrolledError,
  LocalAuthenticationPasscodeNotSetError,
} from '../errors'
import { missingNativeBuild } from '../nativeError'
import type { LocalAuthenticationStatus } from './contracts'

export type { LocalAuthenticationStatus }

export const LocalAuthentication = Object.freeze({
  LockoutError: LocalAuthenticationLockoutError,
  NotEnrolledError: LocalAuthenticationNotEnrolledError,
  PasscodeNotSetError: LocalAuthenticationPasscodeNotSetError,
  canEvaluatePolicy: (): LocalAuthenticationStatus => ({
    available: false,
    biometryType: 'none',
  }),
  evaluatePolicy: (_reason: string): Promise<boolean> =>
    Promise.reject(missingNativeBuild('LocalAuthentication.evaluatePolicy')),
})
