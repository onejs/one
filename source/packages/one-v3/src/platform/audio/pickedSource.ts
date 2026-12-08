import { objectURLBlob, objectURLFile } from '@one/runtime/web/dom-file'

// a native player opens files by path: an object URL plays when it names a
// file the picker chose, and an in-memory audio blob plays as a data URI,
// which the native players already take. the bytes of a memory blob are
// settled when the blob exists, so they read without waiting.
export function pickedAudioUri(uri: string): string {
  if (!uri.startsWith('blob:')) return uri
  const file = objectURLFile(uri)
  if (file) return file
  const blob = objectURLBlob(uri)
  if (!blob?.type.startsWith('audio/')) {
    throw new Error(
      'Audio: a blob: source plays when it is a picked file or an audio blob',
    )
  }
  const bytes = Bun.peek(blob.arrayBuffer())
  if (!(bytes instanceof ArrayBuffer)) throw new Error('Audio: the blob is not in memory')
  return `data:${blob.type};base64,${Buffer.from(bytes).toString('base64')}`
}
