import type { PasskeyCreationOptions, PasskeyRequestOptions } from './types'

export function creationRequest({
  rpId,
  rpName,
  challenge,
  user,
}: PasskeyCreationOptions) {
  const type: 'public-key' = 'public-key'
  return {
    rp: { id: rpId, name: rpName },
    challenge,
    user,
    pubKeyCredParams: [{ type, alg: -7 }],
    authenticatorSelection: Object.freeze({
      authenticatorAttachment: 'platform',
      residentKey: 'required',
      userVerification: 'required',
    }),
    attestation: 'none',
  }
}

export function assertionRequest({
  rpId,
  challenge,
  allowCredentials,
}: PasskeyRequestOptions) {
  return {
    rpId,
    challenge,
    allowCredentials: allowCredentials?.map((id) => ({ type: 'public-key', id })),
    userVerification: 'required',
  }
}
