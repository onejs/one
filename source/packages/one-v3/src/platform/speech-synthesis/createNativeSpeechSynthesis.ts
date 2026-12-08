import { rethrowNativeError } from '../nativeError'
import { dispatchSpeechSynthesisEvent } from './events'
import { assertSpeakOptions, assertSpeakText } from './validate'
import type { OneSpeechSynthesis } from '../specs/OneSpeechSynthesis.nitro'
import type { SpeechSynthesisOptions, SpeechSynthesisVoice } from './types'

type Driver = Pick<
  OneSpeechSynthesis,
  'speak' | 'stop' | 'pause' | 'resume' | 'isSpeaking' | 'getAvailableVoices'
>

export function createNativeSpeechSynthesis(
  native: () => Driver,
  readMaxInputLength: () => number,
) {
  function speak(text: string, options?: SpeechSynthesisOptions): void {
    assertSpeakText(text)
    assertSpeakOptions(options)
    const { onStart, onDone, onStopped, onError, ...utterance } = options ?? {}
    const callbacks = { onStart, onDone, onStopped, onError }
    native().speak({ text, ...utterance }, (event) =>
      dispatchSpeechSynthesisEvent(callbacks, event),
    )
  }

  function stop(): Promise<void> {
    return native().stop().catch(rethrowNativeError)
  }

  function pause(): Promise<void> {
    return native().pause().catch(rethrowNativeError)
  }

  function resume(): Promise<void> {
    return native().resume().catch(rethrowNativeError)
  }

  function isSpeaking(): Promise<boolean> {
    return native().isSpeaking().catch(rethrowNativeError)
  }

  function getAvailableVoices(): Promise<SpeechSynthesisVoice[]> {
    return native().getAvailableVoices().catch(rethrowNativeError)
  }

  return Object.freeze({
    get maxInputLength() {
      return readMaxInputLength()
    },
    speak,
    stop,
    pause,
    resume,
    isSpeaking,
    getAvailableVoices,
  })
}
