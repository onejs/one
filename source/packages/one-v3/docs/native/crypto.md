---
title: Crypto
description: Secure random values, digests, and AES-GCM encryption
---

`One.Crypto` hashes and encrypts with Expo Crypto's API: `digest` and
`digestString` (SHA-1, SHA-256, SHA-384, SHA-512, and MD5, in hex or
base64), plus AES-GCM through `AESEncryptionKey`, `AESSealedData`,
`aesEncrypt`, and `aesDecrypt`.

On iOS it is one C++ module over CommonCrypto, with random bytes from
`arc4random_buf`. On the web it uses the browser's WebCrypto, where MD5 is
unavailable. Android has no implementation in its host yet, so `One.Crypto`
is not there.

The standard `crypto` globals (`getRandomValues`, `randomUUID`, and
`crypto.subtle`) are whatever the JavaScript runtime provides; One does not
install them.

## Usage

```tsx
import { AESEncryptionKey, AESSealedData, One } from 'one'

const hash = await One.Crypto.digestString('SHA-256', 'hello')

const key = await AESEncryptionKey.generate()
const sealed = await One.Crypto.aesEncrypt(new Uint8Array([1, 2, 3]), key)
const stored = await sealed.combined('base64')
const opened = await One.Crypto.aesDecrypt(AESSealedData.fromCombined(stored), key)
```

From Expo, the renames are mechanical: `digestStringAsync` is `digestString`,
`aesEncryptAsync` is `aesEncrypt`, `aesDecryptAsync` is `aesDecrypt`, and the
`CryptoDigestAlgorithm` and `CryptoEncoding` values are the same strings
(`'SHA-256'`, `'hex'`). MD2 and MD4 are not offered. On Apple platforms the
GCM tag is always 16 bytes when sealing, as in Expo; Android and web honor
`tagLength`. A sealed value from Expo opens here and the reverse, because the
combined layout (IV, ciphertext, tag) and defaults are the same.

## How it works

`digest` and `digestString` copy the input when called, so changing the
buffer afterwards cannot change the hash, then hash off the JavaScript
thread. AES keys and IVs come from the platform's secure random source;
nothing falls back to `Math.random`. A build without the native module
throws when `One.Crypto` is first used rather than returning weak results.

## API reference

### Digests and encryption

`One.Crypto` is available from `import { One } from 'one'`. The AES key and
sealed-data classes are named imports from `one`.

| Method | Returns |
| --- | --- |
| `One.Crypto.digest(algorithm, data)` | `Promise<ArrayBuffer>` |
| `One.Crypto.digestString(algorithm, text, options?)` | `Promise<string>` |
| `One.Crypto.aesEncrypt(plaintext, key, options?)` | `Promise<AESSealedData>` |
| `One.Crypto.aesDecrypt(sealedData, key, options?)` | `Promise<Uint8Array>`; `Promise<string>` with `output: 'base64'` |

`DigestAlgorithm` is `'MD5'`, `'SHA-1'`, `'SHA-256'`, `'SHA-384'`, or
`'SHA-512'`. `digest` takes an `ArrayBuffer` or a typed-array view and returns
raw hash bytes. `digestString` encodes its text as UTF-8 before hashing.

<PropsTable
  title="DigestStringOptions"
  source="crypto/types.ts#DigestStringOptions"
  data={[
    {
      "name": "encoding",
      "type": "DigestEncoding",
      "description": "'hex' by default, or 'base64'."
    }
  ]}
/>

AES inputs use `BinaryInput`: a `Uint8Array`, an `ArrayBuffer`, or a base64
string. A string is encoded binary data, so encode text before encrypting it.

<PropsTable
  title="AESEncryptOptions"
  source="crypto/types.ts#AESEncryptOptions"
  data={[
    {
      "name": "additionalData",
      "type": "BinaryInput",
      "description": "Authenticated data that is verified but not encrypted or stored in the sealed result."
    },
    {
      "name": "nonce",
      "type": "GCMNonceParam",
      "description": "Omit for a fresh random 12-byte IV; pass { length } for another random size or { bytes } for an explicit IV."
    },
    {
      "name": "tagLength",
      "type": "number",
      "description": "Tag bytes: 16 by default, or 15, 14, 13, 12, 8, 4. Apple encryption always produces 16."
    }
  ]}
/>

<PropsTable
  title="AESDecryptOptions"
  source="crypto/types.ts#AESDecryptOptions"
  data={[
    {
      "name": "additionalData",
      "type": "BinaryInput",
      "description": "The same authenticated data passed when encrypting."
    },
    {
      "name": "output",
      "type": "'base64' | 'bytes'",
      "description": "Plaintext bytes by default, or a base64 string."
    }
  ]}
/>

### AES keys

| Method | Returns |
| --- | --- |
| `AESEncryptionKey.generate(size?)` | A promise of a new key; size is 128, 192, or 256 bits, default 256 |
| `AESEncryptionKey.import(bytes)` | A promise of a key from a `Uint8Array` |
| `AESEncryptionKey.import(text, encoding)` | A promise of a key from `'hex'` or `'base64'` |
| `key.bytes()` | A promise of a copy of the raw key bytes |
| `key.encoded(encoding)` | A promise of the key as `'hex'` or `'base64'` |

`key.size` is its size in bits. Exported key bytes are secrets; keep them in
[SecureStore](secure-store.md) or another protected location if the key
must survive a restart. The combined encrypted payload does not contain the key.

### Sealed data

| Method or property | Result |
| --- | --- |
| `AESSealedData.fromCombined(data, config?)` | Parse IV, ciphertext, and tag from one binary input |
| `AESSealedData.fromParts(iv, ciphertext, tag)` | Build from three binary inputs |
| `AESSealedData.fromParts(iv, ciphertextWithTag, tagLength?)` | Split an appended tag, default 16 bytes |
| `sealed.ivSize`, `sealed.tagSize`, `sealed.combinedSize` | Byte lengths |
| `sealed.iv(encoding?)`, `sealed.tag(encoding?)` | A promise of bytes, or a string with `'base64'` |
| `sealed.ciphertext({ encoding, includeTag })` | A promise of ciphertext as `'bytes'` or `'base64'`, optionally with its tag |
| `sealed.combined(encoding?)` | A promise of IV + ciphertext + tag as bytes, or a string with `'base64'` |

<PropsTable
  title="AESSealedDataConfig"
  source="crypto/types.ts#AESSealedDataConfig"
  data={[
    {
      "name": "ivLength",
      "type": "number",
      "description": "IV prefix length in bytes; default 12."
    },
    {
      "name": "tagLength",
      "type": "number",
      "description": "Authentication tag suffix length in bytes; default 16."
    }
  ]}
/>

The combined format carries no lengths. If encryption used a non-default IV
or tag length, save those sizes alongside the payload and pass them to
`fromCombined`. Additional authenticated data is also supplied separately.
Decrypt rejects if the key, tag, ciphertext, or authenticated data does not match.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Digest | CommonCrypto | Not in the host | WebCrypto |
| AES-GCM | CommonCrypto | Not in the host | WebCrypto |
| GCM tag when sealing | Always 16 bytes | Not in the host | `tagLength` |
| MD5 | Yes | Not in the host | Rejects |

## Limits and gotchas

- **MD5 is a checksum.** It works on iOS only; never use it for security.
- **Use a fresh IV for every encryption under a key.** Omitting `nonce`
  generates one. If you pass your own, keeping it unique is up to you.
- **Browser crypto needs a secure context.** Use HTTPS or localhost.
  Importing the module during server rendering is safe; calls need the
  runtime's WebCrypto.

## Examples

### Hash a payload before upload

```ts fileName=sha256Hex.ts
import { One } from 'one'

export async function sha256Hex(data: Uint8Array<ArrayBuffer>) {
  const hash = await One.Crypto.digest('SHA-256', data)
  return [...new Uint8Array(hash)]
    .map((byte) => byte.toString(16).padStart(2, '0'))
    .join('')
}
```

The input is copied when the call starts, so reusing the buffer afterwards
cannot change the hash.
