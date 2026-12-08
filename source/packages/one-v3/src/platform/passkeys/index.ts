import { assertionRequest, creationRequest } from './requests'
import type { PasskeysApi } from './types'

function supportsWebAuthn() {
  return (
    typeof PublicKeyCredential !== 'undefined' &&
    typeof PublicKeyCredential.parseCreationOptionsFromJSON === 'function' &&
    typeof PublicKeyCredential.parseRequestOptionsFromJSON === 'function' &&
    typeof PublicKeyCredential.prototype.toJSON === 'function' &&
    typeof navigator !== 'undefined' &&
    !!navigator.credentials
  )
}

function isNotAllowed(error: unknown) {
  return error instanceof DOMException && error.name === 'NotAllowedError'
}

export const Passkeys: PasskeysApi = Object.freeze<PasskeysApi>({
  async isAvailable() {
    return (
      supportsWebAuthn() &&
      PublicKeyCredential.isUserVerifyingPlatformAuthenticatorAvailable()
    )
  },

  async create(options) {
    if (!supportsWebAuthn()) throw new Error('Passkeys need WebAuthn in a secure context')
    const publicKey = PublicKeyCredential.parseCreationOptionsFromJSON(
      creationRequest(options),
    )
    const credential = await navigator.credentials
      .create({ publicKey })
      .catch((error: unknown) => {
        if (isNotAllowed(error)) return null
        throw error
      })
    if (credential === null) return null
    if (credential instanceof PublicKeyCredential) {
      const result = credential.toJSON()
      const { response } = result
      if ('attestationObject' in response) {
        return {
          ...result,
          response,
          type: 'public-key',
          clientExtensionResults: { ...result.clientExtensionResults },
        }
      }
    }
    throw new Error('Passkeys.create did not return a public key registration')
  },

  async get(options) {
    if (!supportsWebAuthn()) throw new Error('Passkeys need WebAuthn in a secure context')
    const publicKey = PublicKeyCredential.parseRequestOptionsFromJSON(
      assertionRequest(options),
    )
    const credential = await navigator.credentials
      .get({ publicKey })
      .catch((error: unknown) => {
        if (isNotAllowed(error)) return null
        throw error
      })
    if (credential === null) return null
    if (credential instanceof PublicKeyCredential) {
      const result = credential.toJSON()
      const { response } = result
      if ('signature' in response) {
        return {
          ...result,
          response,
          type: 'public-key',
          clientExtensionResults: { ...result.clientExtensionResults },
        }
      }
    }
    throw new Error('Passkeys.get did not return a public key assertion')
  },
})
