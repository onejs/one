---
title: Protected Store
description: Keep device secrets behind biometric or passcode authentication
---

`One.ProtectedStore` keeps secrets that need device authentication to read
or change. Unlike [SecureStore](secure-store.md), every item has an access
policy fixed when it is created. All calls are async, so the system prompt
never blocks JavaScript.

On iOS and macOS items live in the Keychain behind `SecAccessControl` and
unlock through `LAContext`. On Android each item uses a separate
Android Keystore key and the system authentication prompt. Every call
rejects on web. Linux and Windows have no `One.ProtectedStore`.

## Usage

```tsx
import { One } from 'one'

async function saveRecoveryKey(secret: string, nextSecret: string) {
  await One.ProtectedStore.createItem('recovery-key', secret, 'biometryCurrentSet')
  const value = await One.ProtectedStore.getItem(
    'recovery-key',
    'Unlock your recovery key',
    'biometryCurrentSet'
  )
  await One.ProtectedStore.updateItem(
    'recovery-key',
    nextSecret,
    'Update your recovery key',
    'biometryCurrentSet'
  )
  await One.ProtectedStore.deleteItem('recovery-key', 'Remove your recovery key', 'biometryCurrentSet')
  return value
}
```

Every read and change takes the reason the system shows and the policy
the item was created with.

## How it works

Face ID devices need `NSFaceIDUsageDescription`. Set it with
`native.app.ios.faceIdUsageDescription`; without it the iOS build writes a
default sentence.

`userPresence` accepts biometrics or the device passcode.
`biometryCurrentSet` requires the currently enrolled biometrics. On Apple
devices a change in enrollment invalidates the item. Both policies keep the item
on this device and available only while unlocked. Pass the same policy
to later reads and mutations; a mismatch rejects. `updateItem` changes
the value while keeping the policy. `createItem` rejects when the key
exists; delete first to recreate under another policy.

Android prompts on creation with “Save protected item”. For later calls
it shows the reason you pass. Android requires a strong biometric for
`biometryCurrentSet` and also allows a PIN, pattern or password for
`userPresence`. Android [invalidates a biometric key](https://developer.android.com/reference/android/security/keystore/KeyGenParameterSpec.Builder#setInvalidatedByBiometricEnrollment(boolean))
when you enroll a new biometric or remove the last one. Removing just
one of several fingerprints may leave the item accessible to the others.

`getItem` returns null for a missing item. An item invalidated by an
enrollment change cannot be read, but `deleteItem` removes it so the
key can be reused. `updateItem` rejects for a missing key while
`deleteItem` succeeds for one.

Failures reject with an `Error` whose `code` is `E_PROTECTED_STORE_CANCELLED`
(the user cancelled), `E_PROTECTED_STORE_AUTH` (authentication failed),
`E_PROTECTED_STORE_EXISTS` (`createItem` on an existing key),
`E_PROTECTED_STORE_NOT_FOUND` (`updateItem` on a missing key),
`E_PROTECTED_STORE_POLICY` (the policy does not match the item),
`E_PROTECTED_STORE_INPUT` (an empty key or bad argument),
`E_PROTECTED_STORE_MANIFEST` (no Face ID purpose string),
`E_PROTECTED_STORE_GET` (read failed) or `E_PROTECTED_STORE_WRITE`
(write failed).

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "createItem",
      "type": "(key: string, value: string, policy: ProtectedStorePolicy) => Promise<void>",
      "description": "Store a secret, fixing its policy. Rejects when the key exists."
    },
    {
      "name": "getItem",
      "type": "(key: string, reason: string, policy: ProtectedStorePolicy) => Promise<string | null>",
      "description": "Read a secret after authentication. Null when missing."
    },
    {
      "name": "updateItem",
      "type": "(key: string, value: string, reason: string, policy: ProtectedStorePolicy) => Promise<void>",
      "description": "Replace a secret, keeping its policy."
    },
    {
      "name": "deleteItem",
      "type": "(key: string, reason: string, policy: ProtectedStorePolicy) => Promise<void>",
      "description": "Remove a secret. Succeeds when missing."
    }
  ]}
/>

The policy is `userPresence` or `biometryCurrentSet`.

Check failures with `instanceof`:

| Class | Means |
| --- | --- |
| `One.ProtectedStore.CancelledError` | People closed the prompt |
| `One.ProtectedStore.AuthenticationError` | They could not be verified |
| `One.ProtectedStore.NotFoundError` | `updateItem` found no secret under that key |
| `One.ProtectedStore.ExistsError` | `createItem` found one already |

Every other failure is a `One.Error`. See [errors](../native.md#errors).

## Platform differences

| | iOS, macOS | Web |
| --- | --- | --- |
| Store | Keychain | None |
| Unlock | System prompt | |
| Every call | Works | Rejects |

## Limits and gotchas

- **The policy never changes.** It fixes at creation for the item's
  lifetime. Delete and recreate to move a secret to another policy.
- **Enrollment changes kill strict items.** `biometryCurrentSet`
  invalidates on re-enrollment. Catch the read failure, delete, and
  re-enroll the secret.
- **Authenticate from user actions.** Prompts cover the screen, and items
  are available only while the device is unlocked. Never read in the
  background.
- **No fallback.** Where it is unavailable it rejects; it never stores a
  plain copy.

## Examples

### Guard a recovery key

```tsx
import { One } from 'one'

const POLICY = 'biometryCurrentSet' as const

async function readRecoveryKey() {
  const value = await One.ProtectedStore.getItem(
    'recovery-key',
    'Unlock your recovery key',
    POLICY
  )
  if (value === null) {
    await One.ProtectedStore.deleteItem('recovery-key', 'Clear stale key', POLICY)
    return null
  }
  return value
}
```

A `null` read means there is no usable item. Deleting clears any
invalidated entry so the next setup can create the key again.

### Rotate a secret in place

```tsx
import { One } from 'one'

async function rotateToken(next: string) {
  try {
    await One.ProtectedStore.updateItem(
      'api-token',
      next,
      'Rotate your API token',
      'userPresence'
    )
  } catch (error) {
    if (error instanceof One.ProtectedStore.NotFoundError) {
      await One.ProtectedStore.createItem('api-token', next, 'userPresence')
      return
    }
    throw error
  }
}
```

`updateItem` keeps the policy and swaps the value. On first run the key
does not exist yet, so the catch creates it under the same policy.
