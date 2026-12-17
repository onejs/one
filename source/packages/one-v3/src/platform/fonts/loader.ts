import { Crypto } from '../crypto/index.plain.ios'
import { fontsNative } from './backend.sdk'

export function createLoader(onRegistered: Parameters<typeof fontsNative>[1]) {
  return fontsNative(Crypto.digestString, onRegistered)
}
