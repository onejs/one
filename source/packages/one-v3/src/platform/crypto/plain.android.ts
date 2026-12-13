import { createDigestApi } from './digestApi'
import { Crypto as webCrypto } from './index.ts'
import { webDigestSource } from './web'

export { AESEncryptionKey, AESSealedData } from './index.ts'

export const Crypto = Object.freeze({
  ...webCrypto,
  ...createDigestApi(async (algorithm, buffer, offset, length) => {
    if (algorithm !== 'MD5') return webDigestSource(algorithm, buffer, offset, length)
    const bytes = new Uint8Array(buffer, offset, length)
    return new Uint8Array(new Bun.CryptoHasher('md5').update(bytes).digest()).buffer
  }),
})
