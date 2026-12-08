---
title: "Passkeys"
description: "Passwordless WebAuthn passkey registration and sign-in across web, iOS, macOS, and Android 14+."
---

`One.Passkeys` registers a passkey (`create`) and signs in with one (`get`). It uses the browser's WebAuthn API on web, `ASAuthorization` with Associated Domains on iOS and macOS, and Credential Manager on Android 14 and later. Linux has no implementation: `One.Passkeys` is missing there.

## Usage

Check `isAvailable()` before showing a passkey button. Pass the `challenge`, `user.id` and `allowCredentials` your server issued as base64url strings. `rpId` is the bare domain, with no scheme or port. Dismissing the system sheet resolves `null`.

```ts fileName=lib/passkeys.ts
import {
  One,
  type PasskeyCreationOptions,
  type PasskeyRequestOptions,
} from 'one'

export async function registerPasskey(options: PasskeyCreationOptions) {
  if (!(await One.Passkeys.isAvailable())) return null
  const registration = await One.Passkeys.create(options)
  if (!registration) return null
  // Send registration to your server to verify challenge, rpId, and attestationObject
  return registration
}

export async function signInWithPasskey(options: PasskeyRequestOptions) {
  if (!(await One.Passkeys.isAvailable())) return null
  const assertion = await One.Passkeys.get(options)
  if (!assertion) return null
  // Send assertion to your server to verify challenge, rpId, and signature
  return assertion
}
```

## Platform setup

| Platform | Setup |
| --- | --- |
| Web | Works on secure pages (`https://` or `localhost`) in browsers with WebAuthn platform authenticators. |
| iOS | Add `webcredentials:example.com` to `native.app.ios.associatedDomains` in `one.config.ts`, sign with the Associated Domains capability, and publish your app identifier under `webcredentials.apps` in `https://example.com/.well-known/apple-app-site-association`. |
| macOS | Include the matching `com.apple.developer.associated-domains` entitlement in your app signing entitlements. |
| Android 14+ (API 34+) | Publish `https://example.com/.well-known/assetlinks.json` listing your `native.app.android.applicationId` and signing certificate SHA-256 fingerprint with `delegate_permission/common.get_login_creds`. |

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.myapp',
        associatedDomains: ['webcredentials:example.com'],
      },
      android: {
        applicationId: 'com.example.myapp',
      },
    },
  },
} satisfies OneProjectOptions
```

## API reference

| Method | Signature | Description |
| --- | --- | --- |
| `isAvailable` | `() => Promise<boolean>` | Whether this device can use passkeys. Always `false` below Android 14. |
| `create` | `(options: PasskeyCreationOptions) => Promise<PasskeyRegistration \| null>` | Registers a new passkey. Resolves `null` when cancelled. |
| `get` | `(options: PasskeyRequestOptions) => Promise<PasskeyAssertion \| null>` | Signs a sign-in challenge. Resolves `null` when cancelled. |

### Option types

| Type | Fields |
| --- | --- |
| `PasskeyCreationOptions` | `{ rpId: string; rpName: string; challenge: string; user: { id: string; name: string; displayName: string } }` |
| `PasskeyRequestOptions` | `{ rpId: string; challenge: string; allowCredentials?: readonly string[] }` |

Each result carries `id`, `rawId`, `type: 'public-key'`, `clientExtensionResults` and a `response`: `clientDataJSON` and `attestationObject` for `create`; `clientDataJSON`, `authenticatorData`, `signature` and an optional `userHandle` for `get`. Verify them on your server, including the challenge and `rpId`, before creating a session.

## Platform differences

| Capability | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| Backend | `ASAuthorization` | `ASAuthorization` | Credential Manager (API 34+) | Missing | WebAuthn |
| Cancel | Resolves `null` | Resolves `null` | Resolves `null` | | Resolves `null` |

## Related

- [Local Authentication (Face ID / Touch ID / Biometrics)](local-authentication.md)
- [Sign in with Apple](auth.md)
- [Authentication and passkeys guide](../guides-authentication.md)
