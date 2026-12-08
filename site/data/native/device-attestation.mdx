---
title: Device Attestation
description: App Attest keys and assertions, or a DeviceCheck token, on iOS
---

`One.DeviceAttestation` proves to your server that requests come from a
genuine app on a genuine device. App Attest mints a per-installation key,
attests it once, and signs later assertions with a counter your server
checks. DeviceCheck mints a token your server trades for two persistent
device bits. Check availability before starting either flow: both depend
on the device and app registration.

On iOS it uses `DCAppAttestService` and `DCDevice` from DeviceCheck.
Android has no implementation yet, and its host does not include
`One.DeviceAttestation`. On web both capabilities read false, and every
key, token, attestation, and assertion call rejects.

## Usage

```tsx
import { One } from 'one'

function hashChallenge(challenge: string) {
  return One.Crypto.digestString('SHA-256', challenge, { encoding: 'base64' })
}

const { appAttest, deviceCheck } = One.DeviceAttestation.getAvailability()

if (appAttest) {
  const keyId = await One.DeviceAttestation.generateKey()
  const attestation = await One.DeviceAttestation.attestKey(keyId, await hashChallenge('enroll'))
  const assertion = await One.DeviceAttestation.generateAssertion(keyId, await hashChallenge('login'))
  console.log(keyId, attestation, assertion)
}

if (deviceCheck) {
  const token = await One.DeviceAttestation.generateDeviceToken()
  console.log(token)
}
```

Availability is synchronous. Save the key id for each account and
install; your server verifies the attestation certificate, app id,
challenge, and later assertion signatures and counters.

## How it works

Both hash arguments are standard base64 of exactly 32 SHA-256 bytes.
Hash unique client data that includes a server challenge. Reuse one key
id for later assertions; a new key per request throws away the
per-install identity. The client returns Apple's data as base64 and
verifies nothing. Only your server, through Apple's API, can read or set
the two DeviceCheck bits.

Register the app ID for the services in the Apple Developer account.
App Attest uses Apple's development environment for a development build
unless the entitlement says otherwise, and development keys never work
in production. App Store and TestFlight distribution use production
regardless of a development entitlement.

Invalid key ids and hashes that are not canonical base64 of 32 bytes
reject with `E_DEVICE_ATTESTATION_INPUT`. Unsupported hardware or app
contexts reject with `E_DEVICE_ATTESTATION_UNAVAILABLE`. Apple's own
failures reject with `E_DEVICE_ATTESTATION_GENERATE`, `_ATTEST`,
`_ASSERTION`, or `_TOKEN`.

## API reference

<PropsTable
  title="Methods"
  source="specs/OneDeviceAttestation.nitro.ts#OneDeviceAttestation"
  data={[
    {
      "name": "getAvailability",
      "type": "() => DeviceAttestationAvailability",
      "description": "Whether App Attest and DeviceCheck run here."
    },
    {
      "name": "generateKey",
      "type": "() => Promise<string>",
      "description": "Mint a key. Resolves with its id."
    },
    {
      "name": "attestKey",
      "type": "(keyId: string, clientDataHashBase64: string) => Promise<string>",
      "description": "Attest a key over a hashed challenge."
    },
    {
      "name": "generateAssertion",
      "type": "(keyId: string, clientDataHashBase64: string) => Promise<string>",
      "description": "Sign a hashed challenge with a key."
    },
    {
      "name": "generateDeviceToken",
      "type": "() => Promise<string>",
      "description": "Mint a DeviceCheck token."
    }
  ]}
/>

<PropsTable
  title="Availability"
  source="device-attestation/contracts.ts#DeviceAttestationAvailability"
  data={[
    {
      "name": "appAttest",
      "type": "boolean",
      "description": "Whether App Attest keys run here."
    },
    {
      "name": "deviceCheck",
      "type": "boolean",
      "description": "Whether DeviceCheck tokens run here."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| App Attest | DeviceCheck | Not implemented | Rejects |
| DeviceCheck | DeviceCheck | Not in the host | Rejects |
| Available | Per device | Not in the host | Never |

## Limits and gotchas

- **The client proves nothing by itself.** Every attestation,
  assertion, and token needs your server to verify it with Apple.
- **One key per install.** Reuse the key id for the account and install.
  A new key per request loses the identity.
- **Hashes are exactly 32 bytes.** Hash the challenge with SHA-256 and
  base64 the digest; anything else rejects.
- **Environments do not mix.** Development keys fail production
  verification.
- **Prove on registered hardware.** Simulators cover availability and
  rejection only; real keys need a physical device.

## Examples

### Attest a fresh install

```tsx
import { One } from 'one'

function hashChallenge(challenge: string) {
  return One.Crypto.digestString('SHA-256', challenge, { encoding: 'base64' })
}

async function attestInstall(challenge: string) {
  if (!One.DeviceAttestation.getAvailability().appAttest) return null
  const keyId = await One.DeviceAttestation.generateKey()
  const attestation = await One.DeviceAttestation.attestKey(keyId, await hashChallenge(challenge))
  return { keyId, challenge, attestation }
}
```

Send the challenge to the server with the key id and attestation, so it
can check all three together. Keep the key id; later launches assert
with it instead of making a new key.

### Assert on a sensitive request

```tsx
import { One } from 'one'

async function authorizedFetch(keyId: string, challenge: string, url: string) {
  const hash = await One.Crypto.digestString('SHA-256', challenge, { encoding: 'base64' })
  const assertion = await One.DeviceAttestation.generateAssertion(keyId, hash)
  return fetch(url, {
    headers: { 'x-attestation': assertion, 'x-challenge': challenge },
  })
}
```

Each sensitive request carries a new assertion over a new server
challenge. The server checks the signature and that the counter rose
before accepting the call.

### Read the DeviceCheck bits server-side

```tsx
import { One } from 'one'

async function deviceBits() {
  if (!One.DeviceAttestation.getAvailability().deviceCheck) return null
  const token = await One.DeviceAttestation.generateDeviceToken()
  const response = await fetch('https://example.com/device-bits', {
    method: 'POST',
    body: JSON.stringify({ token }),
  })
  return (await response.json()) as { bit0: boolean; bit1: boolean }
}
```

The token is opaque to the client; only the server, through Apple's
API, reads or sets the two bits.
