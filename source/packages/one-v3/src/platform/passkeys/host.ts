import { assertionRequest, creationRequest } from './requests'
import type { PasskeyAssertion, PasskeyRegistration, PasskeysApi } from './types'

declare global {
  function __peachCall(op: 'passkeysAvailable'): boolean
  function __peachCall(
    op: 'passkeysCreate' | 'passkeysGet',
    request: string,
  ): Promise<string | null>
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value)
}

function credential(json: string): Omit<PasskeyRegistration, 'response'> & {
  response: Record<string, unknown> & { clientDataJSON: string }
} {
  const value: unknown = JSON.parse(json)
  if (
    !isRecord(value) ||
    typeof value.id !== 'string' ||
    typeof value.rawId !== 'string' ||
    value.type !== 'public-key' ||
    !isRecord(value.response) ||
    typeof value.response.clientDataJSON !== 'string' ||
    !isRecord(value.clientExtensionResults)
  )
    throw new Error('The OS returned an invalid passkey credential')
  const { authenticatorAttachment } = value
  return {
    id: value.id,
    rawId: value.rawId,
    type: value.type,
    ...(typeof authenticatorAttachment === 'string' ? { authenticatorAttachment } : {}),
    clientExtensionResults: value.clientExtensionResults,
    response: { ...value.response, clientDataJSON: value.response.clientDataJSON },
  }
}

export const Passkeys: PasskeysApi = Object.freeze<PasskeysApi>({
  async isAvailable() {
    return __peachCall('passkeysAvailable')
  },

  async create(options): Promise<PasskeyRegistration | null> {
    const json = await __peachCall(
      'passkeysCreate',
      JSON.stringify(creationRequest(options)),
    )
    if (json === null) return null
    const { response, ...result } = credential(json)
    const { clientDataJSON, attestationObject } = response
    if (typeof attestationObject !== 'string')
      throw new Error('The OS returned an invalid passkey registration')
    return { ...result, response: { clientDataJSON, attestationObject } }
  },

  async get(options): Promise<PasskeyAssertion | null> {
    const json = await __peachCall(
      'passkeysGet',
      JSON.stringify(assertionRequest(options)),
    )
    if (json === null) return null
    const { response, ...result } = credential(json)
    const { clientDataJSON, authenticatorData, signature, userHandle } = response
    if (
      typeof authenticatorData !== 'string' ||
      typeof signature !== 'string' ||
      (userHandle != null && typeof userHandle !== 'string')
    ) {
      throw new Error('The OS returned an invalid passkey assertion')
    }
    return {
      ...result,
      response: {
        clientDataJSON,
        authenticatorData,
        signature,
        userHandle: userHandle ?? undefined,
      },
    }
  },
})
