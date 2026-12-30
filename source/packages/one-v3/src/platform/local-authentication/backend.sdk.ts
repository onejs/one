import { oneError, type OneError } from '../errors'
import {
  Bundle,
  kLAErrorAppCancel,
  kLAErrorBiometryLockout,
  kLAErrorBiometryNotEnrolled,
  kLAErrorPasscodeNotSet,
  kLAErrorSystemCancel,
  kLAErrorUserCancel,
  kLAErrorUserFallback,
  LAContext,
  LAError,
} from './sdk'
import type { OneErrorCode } from '../errorCodes'
import type { LocalAuthenticationStatus } from './contracts'

const policy = 'deviceOwnerAuthenticationWithBiometrics'

function canEvaluatePolicy(): LocalAuthenticationStatus {
  const context = LAContext.init()
  const result = context.canEvaluatePolicy(policy)
  const type = context.biometryType
  return {
    available: result.$ret,
    biometryType:
      type === 'touchID' || type === 'faceID' || type === 'opticID' ? type : 'none',
    errorCode: result.$out.error?.code,
  }
}

function failure(code: OneErrorCode, detail: string, options?: ErrorOptions): OneError {
  return oneError(code, `LocalAuthentication.evaluatePolicy: ${detail}`, options)
}

async function evaluatePolicy(reason: string): Promise<boolean> {
  if (!reason.trim()) throw failure('E_LOCAL_AUTH_REASON', 'reason is required')
  const context = LAContext.init()
  context.localizedFallbackTitle = ''
  context.canEvaluatePolicy(policy)
  if (
    context.biometryType === 'faceID' &&
    typeof Bundle.main.object('NSFaceIDUsageDescription') !== 'string'
  ) {
    throw failure('E_LOCAL_AUTH_MANIFEST', 'set native.app.ios.faceIdUsageDescription')
  }
  try {
    return await context.evaluatePolicy(policy, reason)
  } catch (error) {
    const errorCode =
      error instanceof Error &&
      'domain' in error &&
      error.domain === LAError.errorDomain &&
      'nativeCode' in error
        ? error.nativeCode
        : undefined
    if (
      errorCode === kLAErrorUserCancel ||
      errorCode === kLAErrorAppCancel ||
      errorCode === kLAErrorSystemCancel ||
      errorCode === kLAErrorUserFallback
    )
      return false
    const code =
      errorCode === kLAErrorBiometryLockout
        ? 'E_LOCAL_AUTH_LOCKOUT'
        : errorCode === kLAErrorBiometryNotEnrolled
          ? 'E_LOCAL_AUTH_NOT_ENROLLED'
          : errorCode === kLAErrorPasscodeNotSet
            ? 'E_LOCAL_AUTH_PASSCODE_NOT_SET'
            : 'E_LOCAL_AUTH_FAILED'
    throw failure(
      code,
      error instanceof Error ? error.message : 'authentication failed',
      { cause: error },
    )
  }
}

const backend = { canEvaluatePolicy, evaluatePolicy }

export function localAuthenticationNative() {
  return backend
}
