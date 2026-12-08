import {
  AVSpeechSynthesizer,
  AVSpeechSynthesisVoice,
  AVSpeechUtterance,
  AVSpeechUtteranceDefaultSpeechRate,
  AVSpeechUtteranceMaximumSpeechRate,
  AVSpeechUtteranceMinimumSpeechRate,
} from 'one/macos/AVFAudio'
import type {
  SpeechSynthesisEvent,
  SpeechSynthesisOptions,
  SpeechSynthesisVoice,
} from './types'

type Utterance = Omit<
  SpeechSynthesisOptions,
  'onStart' | 'onDone' | 'onStopped' | 'onError'
> & {
  text: string
}

let synthesizer: AVSpeechSynthesizer | undefined
const pending = new Map<
  AVSpeechUtterance['$identity'],
  (event: SpeechSynthesisEvent) => void
>()

function finish(utterance: AVSpeechUtterance, type: 'done' | 'stopped') {
  const callback = pending.get(utterance.$identity)
  pending.delete(utterance.$identity)
  callback?.({ type })
}

function getSynthesizer() {
  if (synthesizer) return synthesizer
  const next = AVSpeechSynthesizer.init()
  next.delegate = {
    speechSynthesizerDidStart: (_synth, utterance) =>
      pending.get(utterance.$identity)?.({ type: 'start' }),
    speechSynthesizerDidFinish: (_synth, utterance) => finish(utterance, 'done'),
    speechSynthesizerDidCancel: (_synth, utterance) => finish(utterance, 'stopped'),
  }
  return (synthesizer = next)
}

const backend = {
  speak(options: Utterance, callback: (event: SpeechSynthesisEvent) => void) {
    const synth = getSynthesizer()
    const utterance = AVSpeechUtterance.initString(options.text)
    if (options.language)
      utterance.voice = AVSpeechSynthesisVoice.initLanguage(options.language)
    if (options.voice)
      utterance.voice =
        AVSpeechSynthesisVoice.initIdentifier(options.voice) ?? utterance.voice
    if (options.pitch !== undefined) utterance.pitchMultiplier = options.pitch
    if (options.volume !== undefined) utterance.volume = options.volume
    if (options.rate !== undefined) {
      utterance.rate = Math.min(
        AVSpeechUtteranceMaximumSpeechRate,
        Math.max(
          AVSpeechUtteranceMinimumSpeechRate,
          AVSpeechUtteranceDefaultSpeechRate * options.rate,
        ),
      )
    }
    pending.set(utterance.$identity, callback)
    try {
      synth.speak(utterance)
    } catch (error) {
      pending.delete(utterance.$identity)
      callback({
        type: 'error',
        message: error instanceof Error ? error.message : String(error),
      })
    }
  },
  async stop() {
    synthesizer?.stopSpeaking('immediate')
    const stopped = [...pending.values()]
    pending.clear()
    for (const callback of stopped) callback({ type: 'stopped' })
  },
  async pause() {
    synthesizer?.pauseSpeaking('immediate')
  },
  async resume() {
    synthesizer?.continueSpeaking()
  },
  async isSpeaking() {
    return synthesizer?.isSpeaking ?? false
  },
  async getAvailableVoices(): Promise<SpeechSynthesisVoice[]> {
    return AVSpeechSynthesisVoice.speechVoices().map((voice) => ({
      identifier: voice.identifier,
      language: voice.language,
      name: voice.name,
      quality:
        voice.quality === 'premium' || voice.quality === 'enhanced'
          ? 'enhanced'
          : 'default',
    }))
  },
}

export function speechSynthesisNative() {
  return backend
}
