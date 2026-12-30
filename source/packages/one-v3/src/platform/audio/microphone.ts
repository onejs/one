import { validateCallback } from '../validateCallback'
import type {
  Microphone,
  MicrophoneChunk,
  MicrophoneEndReason,
  MicrophoneOptions,
} from './contracts'

export interface MicrophoneSource {
  start(onReady: () => void, onEnd: (reason: MicrophoneEndReason) => void): Promise<void>
  // everything heard since the last read, also after stop
  read(): MicrophoneChunk
  stop(): Promise<void>
}

let last: Promise<void> | undefined

export async function openMicrophone(
  source: MicrophoneSource,
  { onSamples, onEnd }: MicrophoneOptions,
): Promise<Microphone> {
  validateCallback(onSamples, 'Audio.startMicrophone: onSamples must be a function')
  if (onEnd) validateCallback(onEnd, 'Audio.startMicrophone: onEnd must be a function')
  // a stream that is closing still has its last samples to read
  await last
  let closing = false
  let closed = false
  const read = () => {
    if (closed) return
    const chunk = source.read()
    if (chunk.samples.length || chunk.dropped) onSamples(chunk)
  }
  const end = (reason: MicrophoneEndReason) => {
    if (closing) return
    closing = true
    const ending = source
      .stop()
      .then(read)
      .finally(() => {
        closed = true
        onEnd?.(reason)
      })
    last = ending.catch(() => {})
  }
  await source.start(read, end)
  return { stop: () => end('stopped') }
}
