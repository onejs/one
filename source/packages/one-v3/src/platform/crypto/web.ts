import { base64ToBytes } from './bytes'
import type { AesEngine } from './aes'
import type { DigestSource } from './digest'
import type { RunCryptoPrimitive } from './primitives'

// md5 has no WebCrypto algorithm. look up the host lazily so importing under SSR is safe.
function subtle(verb: string): SubtleCrypto {
  const found = globalThis.crypto?.subtle
  if (!found) {
    throw new Error(
      `${verb} needs a browser with WebCrypto or a native build that includes one`,
    )
  }
  return found
}

export const webDigestSource: DigestSource = async (
  algorithm,
  buffer,
  offset,
  length,
) => {
  if (algorithm === 'MD5') {
    throw new Error('Crypto.digest: MD5 needs an iOS or Android build')
  }
  return subtle('Crypto.digest').digest(algorithm, new Uint8Array(buffer, offset, length))
}

async function importKey(raw: Uint8Array<ArrayBuffer>): Promise<CryptoKey> {
  return subtle('Crypto.aesEncrypt').importKey('raw', raw, 'AES-GCM', false, [
    'encrypt',
    'decrypt',
  ])
}

export const webAesEngine: AesEngine = {
  async seal(key, iv, plaintext, additionalData, tagLength) {
    const sealed = await subtle('Crypto.aesEncrypt').encrypt(
      {
        name: 'AES-GCM',
        iv,
        tagLength: tagLength * 8,
        ...(additionalData ? { additionalData } : {}),
      },
      await importKey(key),
      plaintext,
    )
    return new Uint8Array(sealed)
  },
  async open(key, iv, ciphertextWithTag, additionalData, tagLength) {
    try {
      const opened = await subtle('Crypto.aesDecrypt').decrypt(
        {
          name: 'AES-GCM',
          iv,
          tagLength: tagLength * 8,
          ...(additionalData ? { additionalData } : {}),
        },
        await importKey(key),
        ciphertextWithTag,
      )
      return new Uint8Array(opened)
    } catch {
      throw new Error('Crypto.aesDecrypt: authentication failed')
    }
  },
  random(bytes) {
    const getRandomValues = globalThis.crypto?.getRandomValues
    if (typeof getRandomValues !== 'function') {
      throw new Error('secure random: web crypto is unavailable in this browser.')
    }
    getRandomValues.call(globalThis.crypto, bytes)
  },
}

type Curve = 'X25519' | 'Ed25519'

function importPrivateKey(
  subtle: SubtleCrypto,
  curve: Curve,
  raw: Uint8Array<ArrayBuffer>,
  extractable: boolean,
) {
  // rfc 8410 encodes raw curve private keys in a nested octet string.
  const pkcs8 = new Uint8Array(48)
  pkcs8.set([
    0x30,
    0x2e,
    0x02,
    0x01,
    0x00,
    0x30,
    0x05,
    0x06,
    0x03,
    0x2b,
    0x65,
    curve === 'X25519' ? 0x6e : 0x70,
    0x04,
    0x22,
    0x04,
    0x20,
  ])
  pkcs8.set(raw, 16)
  return subtle.importKey('pkcs8', pkcs8, curve, extractable, [
    curve === 'X25519' ? 'deriveBits' : 'sign',
  ])
}

export const runWebCryptoPrimitive: RunCryptoPrimitive = async (
  operation,
  [key, data, extra, aad],
  length = 0,
) => {
  if (operation === 'chachaSeal' || operation === 'chachaOpen') {
    const { chacha } = await import('./chacha')
    return chacha(operation === 'chachaSeal', key, data, extra, aad)
  }

  const engine = subtle('Crypto.' + operation)
  switch (operation) {
    case 'hmac': {
      const signingKey = await engine.importKey(
        'raw',
        key.byteLength === 0 ? new Uint8Array(1) : key,
        { name: 'HMAC', hash: 'SHA-256' },
        false,
        ['sign'],
      )
      return new Uint8Array(await engine.sign('HMAC', signingKey, data))
    }
    case 'hkdf': {
      const inputKey = await engine.importKey('raw', key, 'HKDF', false, ['deriveBits'])
      const result = await engine.deriveBits(
        { name: 'HKDF', hash: 'SHA-256', salt: data, info: extra },
        inputKey,
        length * 8,
      )
      return new Uint8Array(result)
    }
    case 'x25519PublicKey':
    case 'ed25519PublicKey': {
      const curve = operation === 'x25519PublicKey' ? 'X25519' : 'Ed25519'
      const privateKey = await importPrivateKey(engine, curve, key, true)
      const { x } = await engine.exportKey('jwk', privateKey)
      if (typeof x !== 'string' || x.length !== 43) {
        throw new Error(`Crypto: WebCrypto returned an invalid ${curve} public key`)
      }
      return base64ToBytes(
        x.replaceAll('-', '+').replaceAll('_', '/') + '=',
        'Crypto.' + curve,
      )
    }
    case 'x25519SharedSecret': {
      const privateKey = await importPrivateKey(engine, 'X25519', key, false)
      const publicKey = await engine.importKey('raw', data, 'X25519', false, [])
      return new Uint8Array(
        await engine.deriveBits({ name: 'X25519', public: publicKey }, privateKey, 256),
      )
    }
    case 'ed25519Sign': {
      const privateKey = await importPrivateKey(engine, 'Ed25519', key, false)
      return new Uint8Array(await engine.sign('Ed25519', privateKey, data))
    }
    case 'ed25519Verify': {
      const publicKey = await engine.importKey('raw', key, 'Ed25519', false, ['verify'])
      return Uint8Array.of(Number(await engine.verify('Ed25519', publicKey, extra, data)))
    }
  }
}
