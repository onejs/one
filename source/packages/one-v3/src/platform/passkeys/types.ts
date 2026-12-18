export interface PasskeyCreationOptions {
  rpId: string
  rpName: string
  challenge: string
  user: { id: string; name: string; displayName: string }
}

export interface PasskeyRequestOptions {
  rpId: string
  challenge: string
  allowCredentials?: readonly string[]
}

interface PasskeyCredential<Response> {
  id: string
  rawId: string
  type: 'public-key'
  // 'platform' for the device's own authenticator, 'cross-platform' for a roaming one
  // such as a security key or another phone
  authenticatorAttachment?: string
  response: Response
  clientExtensionResults: Record<string, unknown>
}

export type PasskeyRegistration = PasskeyCredential<{
  clientDataJSON: string
  attestationObject: string
}>

export type PasskeyAssertion = PasskeyCredential<{
  clientDataJSON: string
  authenticatorData: string
  signature: string
  userHandle?: string
}>

export interface PasskeysApi {
  isAvailable(): Promise<boolean>
  create(options: PasskeyCreationOptions): Promise<PasskeyRegistration | null>
  get(options: PasskeyRequestOptions): Promise<PasskeyAssertion | null>
}
