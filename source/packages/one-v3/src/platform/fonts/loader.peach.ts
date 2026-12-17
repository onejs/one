import { createDigestApi } from '../crypto/digestApi'
import { webDigestSource } from '../crypto/web'
import { fontsNative } from './backend.sdk'

export function createLoader(onRegistered: Parameters<typeof fontsNative>[1]) {
  const { digestString } = createDigestApi(webDigestSource)
  // the hosted transport fetches assets without a Swift dispatch worker per transfer.
  return fontsNative(digestString, onRegistered, async (uri) => {
    const response = await fetch(uri)
    return response.ok ? response.arrayBuffer() : null
  })
}
