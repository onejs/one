import { createAesApi, type AesEngine } from './aes'
import { createDigestApi } from './digestApi'
import { createCryptoPrimitives } from './primitives'
import type { OneCrypto } from '../specs/OneCrypto.nitro'
import type { Crypto as CryptoApi } from './types'

export type CryptoDriver = Pick<
  OneCrypto,
  'aesEncrypt' | 'aesDecrypt' | 'fillRandomBytes' | 'digest'
> &
  Partial<Pick<OneCrypto, 'runPrimitive'>>

export function createNativeCrypto(driver: () => CryptoDriver) {
  const aesEngine: AesEngine = {
    async seal(key, iv, plaintext, additionalData, tagLength) {
      const sealed = await driver().aesEncrypt(
        key.buffer,
        iv.buffer,
        plaintext.buffer,
        additionalData?.buffer,
        tagLength,
      )
      return new Uint8Array(sealed)
    },
    async open(key, iv, ciphertextWithTag, additionalData, tagLength) {
      const opened = await driver().aesDecrypt(
        key.buffer,
        iv.buffer,
        ciphertextWithTag.buffer,
        additionalData?.buffer,
        tagLength,
      )
      return new Uint8Array(opened)
    },
    random(bytes) {
      driver().fillRandomBytes(bytes.buffer, bytes.byteOffset, bytes.byteLength)
    },
  }
  const aes = createAesApi(aesEngine)
  const digest = createDigestApi((algorithm, buffer, offset, length) =>
    driver().digest(algorithm, buffer, offset, length),
  )
  const primitives = createCryptoPrimitives(async (operation, inputs, length = 0) => {
    const service = driver()
    if (typeof service.runPrimitive !== 'function') {
      throw new Error('Crypto: this native build does not include the crypto primitives')
    }
    const result = await service.runPrimitive(
      operation,
      inputs.map((input) => input.buffer),
      length,
    )
    return new Uint8Array(result)
  })
  const Crypto: CryptoApi = Object.freeze({
    ...digest,
    ...primitives,
    aesEncrypt: aes.aesEncrypt,
    aesDecrypt: aes.aesDecrypt,
  })
  return {
    Crypto,
    AESEncryptionKey: aes.AESEncryptionKey,
    AESSealedData: aes.AESSealedData,
  }
}
