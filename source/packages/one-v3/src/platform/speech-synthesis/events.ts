import type { SpeechSynthesisEvent, SpeechSynthesisOptions } from './types'

export function dispatchSpeechSynthesisEvent(
  options: SpeechSynthesisOptions | undefined,
  event: SpeechSynthesisEvent,
): void {
  switch (event.type) {
    case 'start':
      options?.onStart?.()
      break
    case 'done':
      options?.onDone?.()
      break
    case 'stopped':
      options?.onStopped?.()
      break
    case 'error':
      options?.onError?.(
        new Error(event.message ?? 'SpeechSynthesis.speak: synthesis failed'),
      )
      break
  }
}
