import { createNativeHybrid } from '../nativeHybrid'
import { createNativeCrypto, type CryptoDriver } from './nativeCrypto'

export type { CryptoApi, CryptoInput } from './types'

function isCryptoDriver(value: unknown): value is CryptoDriver {
  return (
    value != null &&
    typeof value === 'object' &&
    (
      [
        'aesEncrypt',
        'aesDecrypt',
        'fillRandomBytes',
        'digest',
      ] satisfies (keyof CryptoDriver)[]
    ).every((name) => typeof Reflect.get(value, name) === 'function')
  )
}

let hybrid: CryptoDriver | undefined
export const { Crypto, AESEncryptionKey, AESSealedData } = createNativeCrypto(
  () => (hybrid ??= createNativeHybrid('OneCrypto', isCryptoDriver)),
)
