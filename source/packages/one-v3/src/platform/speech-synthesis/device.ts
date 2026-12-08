import { listenToDeviceService, type DeviceServiceCall } from '../deviceService'
import { dispatchSpeechSynthesisEvent } from './events'
import { assertSpeakOptions, assertSpeakText } from './validate'
import type {
  SpeechSynthesisEvent,
  SpeechSynthesisOptions,
  SpeechSynthesisVoice,
} from './types'

function isSynthesisEvent(value: unknown): value is SpeechSynthesisEvent {
  return (
    value !== null &&
    typeof value === 'object' &&
    'type' in value &&
    (value.type === 'start' ||
      value.type === 'done' ||
      value.type === 'stopped' ||
      value.type === 'error') &&
    (!('message' in value) || typeof value.message === 'string')
  )
}

export function createDeviceSpeechSynthesis(
  call: DeviceServiceCall,
  maxInputLength: () => number,
  canPause: boolean,
) {
  let nextUtterance = 0

  function speak(text: string, options?: SpeechSynthesisOptions) {
    assertSpeakText(text)
    assertSpeakOptions(options)
    const id = ++nextUtterance
    const detach = listenToDeviceService(`tts/${id}`, isSynthesisEvent, (event) => {
      if (event.type !== 'start') detach()
      dispatchSpeechSynthesisEvent(options, event)
    })
    void call('Synthesis', 'speak', {
      id,
      text,
      language: options?.language,
      voice: options?.voice,
      pitch: options?.pitch,
      rate: options?.rate,
      volume: options?.volume,
    }).catch((error) => {
      detach()
      options?.onError?.(error)
    })
  }

  return Object.freeze({
    get maxInputLength() {
      return maxInputLength()
    },
    speak,
    stop: () => call('Synthesis', 'stop').then(() => {}),
    async pause() {
      if (canPause) await call('Synthesis', 'pause')
    },
    async resume() {
      if (canPause) await call('Synthesis', 'resume')
    },
    isSpeaking: () => call<boolean>('Synthesis', 'isSpeaking'),
    getAvailableVoices: () =>
      call<SpeechSynthesisVoice[]>('Synthesis', 'getAvailableVoices'),
  })
}
