import type { LocalAuthenticationStatus } from './contracts'

declare global {
  function __peachCall(op: 'localAuthenticationStatus'): LocalAuthenticationStatus
  function __peachCall(
    op: 'localAuthenticate',
    reason: string,
    done: (success: boolean, code: string | null, message: string | null) => void,
  ): boolean
}

function failure(code: string, message: string) {
  return Object.assign(new Error(`LocalAuthentication.evaluatePolicy: ${message}`), {
    code,
  })
}

export const LocalAuthentication = Object.freeze({
  canEvaluatePolicy: () => __peachCall('localAuthenticationStatus'),
  async evaluatePolicy(reason: string): Promise<boolean> {
    if (!reason.trim()) throw failure('E_LOCAL_AUTH_REASON', 'reason is required')
    return new Promise((resolve, reject) => {
      const started = __peachCall(
        'localAuthenticate',
        reason,
        (success, code, message) => {
          if (code === null) resolve(success)
          else reject(failure(code, message ?? 'authentication failed'))
        },
      )
      if (!started)
        reject(failure('E_LOCAL_AUTH_UNAVAILABLE', 'cannot present a biometric prompt'))
    })
  },
})
