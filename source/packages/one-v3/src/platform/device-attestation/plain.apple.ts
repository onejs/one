import { rethrowNativeError } from '../nativeError'
import { deviceAttestationNative } from './backend'
import type { DeviceAttestationAvailability } from './contracts'

export type { DeviceAttestationAvailability } from './contracts'

function native() {
  return deviceAttestationNative()
}

function getAvailability(): DeviceAttestationAvailability {
  try {
    return native().getAvailability()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

function generateKey(): Promise<string> {
  return native().generateKey().catch(rethrowNativeError)
}

function attestKey(keyId: string, clientDataHashBase64: string): Promise<string> {
  return native().attestKey(keyId, clientDataHashBase64).catch(rethrowNativeError)
}

function generateAssertion(keyId: string, clientDataHashBase64: string): Promise<string> {
  return native().generateAssertion(keyId, clientDataHashBase64).catch(rethrowNativeError)
}

function generateDeviceToken(): Promise<string> {
  return native().generateDeviceToken().catch(rethrowNativeError)
}

export const DeviceAttestation = Object.freeze({
  getAvailability,
  generateKey,
  attestKey,
  generateAssertion,
  generateDeviceToken,
})
