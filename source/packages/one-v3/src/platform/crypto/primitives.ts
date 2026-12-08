import type { CryptoInput, CryptoPrimitives } from './types'

type CryptoOperation =
  | 'hmac'
  | 'hkdf'
  | 'x25519PublicKey'
  | 'x25519SharedSecret'
  | 'ed25519PublicKey'
  | 'ed25519Sign'
  | 'ed25519Verify'
  | 'chachaSeal'
  | 'chachaOpen'

export type RunCryptoPrimitive = (
  operation: CryptoOperation,
  inputs: Uint8Array<ArrayBuffer>[],
  length?: number,
) => Promise<Uint8Array<ArrayBuffer>>

const empty = new Uint8Array(0)

function bytes(input: CryptoInput, size?: number): Uint8Array<ArrayBuffer> {
  if (!(input instanceof Uint8Array || input instanceof ArrayBuffer)) {
    throw new TypeError('Crypto: expected a Uint8Array or ArrayBuffer')
  }
  if (size !== undefined && input.byteLength !== size) {
    throw new RangeError(`Crypto: expected ${size} bytes, got ${input.byteLength}`)
  }
  return input instanceof ArrayBuffer
    ? new Uint8Array(input.slice(0))
    : new Uint8Array(input)
}

export function createCryptoPrimitives(run: RunCryptoPrimitive): CryptoPrimitives {
  function chacha(nonceSize: 12 | 24) {
    return Object.freeze({
      async seal(
        key: CryptoInput,
        nonce: CryptoInput,
        plaintext: CryptoInput,
        additionalData?: CryptoInput,
      ) {
        return run('chachaSeal', [
          bytes(key, 32),
          bytes(nonce, nonceSize),
          bytes(plaintext),
          additionalData === undefined ? empty : bytes(additionalData),
        ])
      },
      async open(
        key: CryptoInput,
        nonce: CryptoInput,
        ciphertext: CryptoInput,
        additionalData?: CryptoInput,
      ) {
        const sealed = bytes(ciphertext)
        if (sealed.byteLength < 16) {
          throw new Error('Crypto: ChaCha20-Poly1305 authentication failed')
        }
        return run('chachaOpen', [
          bytes(key, 32),
          bytes(nonce, nonceSize),
          sealed,
          additionalData === undefined ? empty : bytes(additionalData),
        ])
      },
    })
  }

  return {
    async hmac(key, data) {
      return run('hmac', [bytes(key), bytes(data)])
    },
    async hkdf(key, salt, info, length) {
      if (!Number.isInteger(length) || length < 0 || length > 255 * 32) {
        throw new RangeError('Crypto.hkdf: length must be between 0 and 8160 bytes')
      }
      const inputs = [
        bytes(key),
        salt === undefined ? empty : bytes(salt),
        info === undefined ? empty : bytes(info),
      ]
      return length === 0 ? new Uint8Array(0) : run('hkdf', inputs, length)
    },
    x25519: Object.freeze({
      async getPublicKey(privateKey: CryptoInput) {
        return run('x25519PublicKey', [bytes(privateKey, 32)])
      },
      async getSharedSecret(privateKey: CryptoInput, publicKey: CryptoInput) {
        return run('x25519SharedSecret', [bytes(privateKey, 32), bytes(publicKey, 32)])
      },
    }),
    ed25519: Object.freeze({
      async getPublicKey(privateKey: CryptoInput) {
        return run('ed25519PublicKey', [bytes(privateKey, 32)])
      },
      async sign(message: CryptoInput, privateKey: CryptoInput) {
        return run('ed25519Sign', [bytes(privateKey, 32), bytes(message)])
      },
      async verify(signature: CryptoInput, message: CryptoInput, publicKey: CryptoInput) {
        const key = bytes(publicKey, 32)
        const tag = bytes(signature)
        if (tag.byteLength !== 64) return false
        const result = await run('ed25519Verify', [key, bytes(message), tag])
        return result[0] === 1
      },
    }),
    chacha20Poly1305: chacha(12),
    xchacha20Poly1305: chacha(24),
  }
}
