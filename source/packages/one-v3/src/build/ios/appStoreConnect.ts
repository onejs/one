import { statSync } from 'node:fs'
import { resolve } from 'node:path'

export function appStoreConnectKey() {
  const { APPLE_API_KEY_FILE, APPLE_API_KEY, APPLE_API_ISSUER } = process.env
  if (
    !APPLE_API_KEY_FILE ||
    !statSync(APPLE_API_KEY_FILE, { throwIfNoEntry: false })?.isFile() ||
    !APPLE_API_KEY ||
    !APPLE_API_ISSUER
  ) {
    throw new Error(
      'set APPLE_API_KEY_FILE, APPLE_API_KEY and APPLE_API_ISSUER for an App Store Connect team key',
    )
  }
  return {
    file: resolve(APPLE_API_KEY_FILE),
    id: APPLE_API_KEY,
    issuer: APPLE_API_ISSUER,
  }
}
