---
title: Local Authentication
description: Gate an action behind Face ID, Touch ID, or Android biometrics
---

`One.LocalAuthentication` asks the user to prove they own the device
before a protected action: unlocking an account, revealing a secret,
confirming a payment. It accepts a biometric match only (face or
fingerprint) and shows no passcode fallback button.

On iOS and macOS it uses `LAContext` from the LocalAuthentication
framework. On Android 11 (API 30) and later it uses the platform
`BiometricManager` and `BiometricPrompt` with strong biometrics. On web
it is always unavailable and `evaluatePolicy` rejects. On Linux
`One.LocalAuthentication` is missing.

## Usage

```tsx
import { One } from 'one'

const status = One.LocalAuthentication.canEvaluatePolicy()
if (status.available) {
  const ok = await One.LocalAuthentication.evaluatePolicy('Unlock your saved account')
  if (ok) {
    // continue to the protected action
  }
}
```

`canEvaluatePolicy` is synchronous. `evaluatePolicy` shows the system
prompt with your reason and resolves `true` on a match, `false` when the
user or the system cancels.

## How it works

On iOS and macOS each call creates a new `LAContext` and evaluates
`deviceOwnerAuthenticationWithBiometrics`. `biometryType` is the
context's biometry type, and `errorCode` is the `LAError` code when the
policy cannot be evaluated. Evaluation sets an empty fallback title,
which hides the passcode button. Cancelling, a system cancel, and the
fallback action all resolve `false`.

On Face ID devices the app needs `NSFaceIDUsageDescription`. Set it with
`native.app.ios.faceIdUsageDescription`; when you leave it out, the iOS
build writes a default sentence naming your app. Without the key,
`evaluatePolicy` rejects with `E_LOCAL_AUTH_MANIFEST` before prompting.

On Android, `canEvaluatePolicy` calls `BiometricManager.canAuthenticate`
with `BIOMETRIC_STRONG`. `biometryType` is `'unknown'` because Android
does not say which kind is enrolled, or `'none'` when the device has no
biometric hardware; `errorCode` is the `canAuthenticate` result. The
prompt's title is your reason, with a Cancel button. A failed read is
not final: the prompt stays up until a match, a cancel, or a lockout.
Only one prompt can be open; a second call while one is up rejects with
`E_LOCAL_AUTH_UNAVAILABLE`. The `USE_BIOMETRIC` permission is already in
the app manifest.

Every failure rejects with an `Error` whose `code` is one of the values
below.

| `code` | When |
| --- | --- |
| `E_LOCAL_AUTH_REASON` | The reason is empty or only whitespace. |
| `E_LOCAL_AUTH_LOCKOUT` | Too many failed attempts locked biometrics. |
| `E_LOCAL_AUTH_NOT_ENROLLED` | No face or fingerprint is enrolled. |
| `E_LOCAL_AUTH_PASSCODE_NOT_SET` | iOS and macOS: the device has no passcode. |
| `E_LOCAL_AUTH_MANIFEST` | iOS: Face ID without `NSFaceIDUsageDescription`. |
| `E_LOCAL_AUTH_UNAVAILABLE` | Android: the prompt could not open (below API 30, or another prompt is up). |
| `E_LOCAL_AUTH_FAILED` | Any other failure. |

## API reference

<PropsTable
  title="Methods"
  source="specs/OneLocalAuthentication.nitro.ts#OneLocalAuthentication"
  data={[
    {
      "name": "canEvaluatePolicy",
      "type": "() => LocalAuthenticationStatus",
      "description": "Whether biometrics can be evaluated right now, and which kind."
    },
    {
      "name": "evaluatePolicy",
      "type": "(reason: string) => Promise<boolean>",
      "description": "Prompt for a biometric match. Resolves false when cancelled."
    }
  ]}
/>

<PropsTable
  title="LocalAuthenticationStatus"
  source="local-authentication/contracts.ts#LocalAuthenticationStatus"
  data={[
    {
      "name": "available",
      "type": "boolean",
      "description": "True when the biometric policy can be evaluated."
    },
    {
      "name": "biometryType",
      "type": "'none' | 'touchID' | 'faceID' | 'opticID' | 'unknown'",
      "description": "The biometry kind. Android reports 'unknown' or 'none'."
    },
    {
      "name": "errorCode",
      "type": "number | undefined",
      "description": "The platform result code when the policy cannot be evaluated."
    }
  ]}
/>

## Platform differences

| | iOS, macOS | Android | Web |
| --- | --- | --- | --- |
| Backend | `LAContext` | `BiometricPrompt` (API 30+) | None |
| `biometryType` | `touchID`, `faceID`, `opticID` or `none` | `unknown` or `none` | `none` |
| `errorCode` | `LAError` code | `canAuthenticate` result | None |
| Setup | Face ID purpose string (default written) | None | |

## Limits and gotchas

- **No passcode button.** A user who cannot match biometrics has no way
  through this prompt, so offer your own password or PIN screen.
- **Call it from a tap.** The prompt covers the screen, so start it from
  a user action, not on mount or in the background.
- **`false` means cancelled.** Return to a calm idle state. Real failures
  throw, and their class says what went wrong.
- **Branch on `available`, not on the kind.** Android never reports a
  specific kind.

## Examples

### Unlock a protected screen

```tsx
import { useState, type ReactNode } from 'react'
import { One } from 'one'

function UnlockGate({ children }: { children: ReactNode }) {
  const [unlocked, setUnlocked] = useState(false)
  const [failed, setFailed] = useState(false)
  const status = One.LocalAuthentication.canEvaluatePolicy()

  if (unlocked) return <>{children}</>
  if (!status.available) return <span>Biometrics are not available on this device.</span>

  async function unlock() {
    try {
      setUnlocked(await One.LocalAuthentication.evaluatePolicy('Unlock your saved account'))
    } catch {
      setFailed(true)
    }
  }

  return (
    <>
      <button type="button" onClick={unlock}>Unlock with biometrics</button>
      {failed ? <span>Authentication failed. Try again.</span> : null}
    </>
  )
}
```

A cancel resolves `false` and leaves the gate locked without an error
message.

### Confirm a payment

```tsx
import { useState } from 'react'
import { One } from 'one'

function PayButton({ pay }: { pay: () => void }) {
  const [message, setMessage] = useState('')

  async function confirm() {
    try {
      const ok = await One.LocalAuthentication.evaluatePolicy('Confirm this payment')
      if (ok) pay()
    } catch (error) {
      if (error instanceof One.LocalAuthentication.LockoutError) {
        setMessage('Too many attempts. Biometrics are locked for now.')
      } else if (error instanceof One.LocalAuthentication.NotEnrolledError) {
        setMessage('No biometrics are enrolled on this device.')
      } else {
        setMessage('Authentication failed. Try again.')
      }
    }
  }

  return (
    <>
      <button type="button" onClick={confirm}>Pay</button>
      {message ? <span>{message}</span> : null}
    </>
  )
}
```

Each failure gets its own message, and a cancel does nothing. A device
without a passcode throws `One.LocalAuthentication.PasscodeNotSetError`.
