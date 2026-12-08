import { pickedAudioUri } from './pickedSource'

declare global {
  function __peachCall(op: 'assetURL', name: string, contents: string): string
}

export function nativeAudioUri(source: string): string {
  const uri = pickedAudioUri(source)
  if (!uri.startsWith('data:audio/')) return uri
  const comma = uri.indexOf(',')
  if (comma < 0 || !uri.slice(0, comma).endsWith(';base64'))
    throw new Error('Audio: expected a base64 audio data URI')
  const data = uri.slice(comma + 1)
  const hash = new Bun.CryptoHasher('sha256').update(data).digest('hex').slice(0, 32)
  return __peachCall('assetURL', `audio-${hash}`, data)
}
