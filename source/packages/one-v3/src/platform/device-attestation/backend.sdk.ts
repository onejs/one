import { oneError, type OneError } from '../errors'
import {
  CharacterSet,
  Data,
  DCAppAttestService,
  DCDevice,
  NSData,
  NSMaxRange,
  NSString,
  NSUTF8StringEncoding,
} from './sdk'
import type { OneErrorCode } from '../errorCodes'

function unavailable(): OneError {
  return oneError(
    'E_DEVICE_ATTESTATION_UNAVAILABLE',
    'App Attest is unavailable on this device',
  )
}

function validKey(keyId: string): boolean {
  const key = NSString.initString(keyId)
  if (!key.trimmingCharacters(CharacterSet.whitespacesAndNewlines)) return false
  if (key.length <= 1024) return true
  // match Swift's Character count for keys containing composed characters.
  let index = 0
  let count = 0
  while (index < key.length && count <= 1024) {
    index = NSMaxRange(key.rangeOfComposedCharacterSequence(index))
    count++
  }
  return count <= 1024
}

function validatedHash(keyId: string, hashBase64: string): ArrayBuffer | null {
  if (!validKey(keyId)) return null
  const encoded = NSString.initString(hashBase64).dataUsing(NSUTF8StringEncoding)
  const hash = encoded ? Data.initBase64EncodedOptions(encoded) : null
  if (
    !hash ||
    hash.byteLength !== 32 ||
    NSData.initData(hash).base64EncodedString() !== hashBase64
  ) {
    return null
  }
  return hash
}

async function result<T>(code: OneErrorCode, pending: Promise<T>): Promise<T> {
  try {
    return await pending
  } catch (error) {
    throw oneError(code, error instanceof Error ? error.message : String(error), {
      cause: error,
    })
  }
}

async function dataResult(
  code: OneErrorCode,
  pending: Promise<ArrayBuffer>,
): Promise<string> {
  return NSData.initData(await result(code, pending)).base64EncodedString()
}

const backend = {
  getAvailability() {
    return {
      appAttest: DCAppAttestService.shared.isSupported,
      deviceCheck: DCDevice.current.isSupported,
    }
  },
  async generateKey(): Promise<string> {
    const service = DCAppAttestService.shared
    if (!service.isSupported) throw unavailable()
    return result('E_DEVICE_ATTESTATION_GENERATE', service.generateKey())
  },
  async attestKey(keyId: string, clientDataHashBase64: string): Promise<string> {
    const hash = validatedHash(keyId, clientDataHashBase64)
    if (!hash)
      throw oneError(
        'E_DEVICE_ATTESTATION_INPUT',
        'attestKey requires a key identifier and a base64 SHA-256 client data hash',
      )
    const service = DCAppAttestService.shared
    if (!service.isSupported) throw unavailable()
    return dataResult('E_DEVICE_ATTESTATION_ATTEST', service.attestKey(keyId, hash))
  },
  async generateAssertion(keyId: string, clientDataHashBase64: string): Promise<string> {
    const hash = validatedHash(keyId, clientDataHashBase64)
    if (!hash)
      throw oneError(
        'E_DEVICE_ATTESTATION_INPUT',
        'generateAssertion requires a key identifier and a base64 SHA-256 client data hash',
      )
    const service = DCAppAttestService.shared
    if (!service.isSupported) throw unavailable()
    return dataResult(
      'E_DEVICE_ATTESTATION_ASSERTION',
      service.generateAssertion(keyId, hash),
    )
  },
  async generateDeviceToken(): Promise<string> {
    const device = DCDevice.current
    if (!device.isSupported) {
      throw oneError(
        'E_DEVICE_ATTESTATION_UNAVAILABLE',
        'DeviceCheck is unavailable on this device',
      )
    }
    return dataResult('E_DEVICE_ATTESTATION_TOKEN', device.generateToken())
  },
}

export function deviceAttestationNative() {
  return backend
}
