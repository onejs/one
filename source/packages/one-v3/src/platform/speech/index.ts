import { Audio } from '../audio'
import type {
  SpeechEvent,
  SpeechErrorCode,
  SpeechPermissionResponse,
  SpeechSession,
  SpeechStartOptions,
} from './types'
export type * from './types'
type Recognition = EventTarget & {
  lang: string
  continuous: boolean
  interimResults: boolean
  start(): void
  stop(): void
  abort(): void
}
function constructor() {
  if (typeof window === 'undefined') return
  const standard = 'SpeechRecognition' in window ? window.SpeechRecognition : undefined
  const webkit =
    'webkitSpeechRecognition' in window ? window.webkitSpeechRecognition : undefined
  const recognizer = standard ?? webkit
  if (typeof recognizer === 'function') return recognizer
}

function isRecognition(value: unknown): value is Recognition {
  return (
    value instanceof EventTarget &&
    'start' in value &&
    typeof value.start === 'function' &&
    'stop' in value &&
    typeof value.stop === 'function' &&
    'abort' in value &&
    typeof value.abort === 'function' &&
    'lang' in value &&
    'continuous' in value &&
    'interimResults' in value
  )
}

function isArrayLike(value: unknown): value is ArrayLike<unknown> {
  return (
    !!value &&
    typeof value === 'object' &&
    'length' in value &&
    typeof value.length === 'number'
  )
}
let abortLatest: (() => void) | undefined
let denied = false
async function permissions(request: boolean): Promise<SpeechPermissionResponse> {
  if (!constructor()) return { status: 'denied', granted: false, canAskAgain: false }
  const microphone = request
    ? await Audio.requestRecordingPermission()
    : await Audio.getRecordingPermissionStatus()
  const status = denied || microphone === 'denied' ? 'denied' : microphone
  return { status, granted: status === 'granted', canAskAgain: status !== 'denied' }
}
function start(
  options: SpeechStartOptions,
  onEvent: (event: SpeechEvent) => void,
): SpeechSession {
  if (typeof onEvent !== 'function')
    throw new TypeError('Speech.start: onEvent must be a function')
  const Recognizer = constructor()
  if (!Recognizer) throw new Error('Speech.start needs an iOS or Android build')
  const recognition: unknown = Reflect.construct(Recognizer, [])
  if (!isRecognition(recognition))
    throw new Error('Speech.start: invalid browser recognizer')
  abortLatest?.()
  recognition.lang = options.lang ?? navigator.language
  recognition.continuous = true
  recognition.interimResults = true
  let active = true,
    transcript = ''
  const emit = (event: SpeechEvent) => {
    if (active) onEvent(event)
  }
  const terminal = (event: SpeechEvent) => {
    if (!active) return
    active = false
    if (abortLatest === abort) abortLatest = undefined
    onEvent(event)
  }
  const abort = () => {
    if (!active) return
    active = false
    if (abortLatest === abort) abortLatest = undefined
    recognition.abort()
  }
  abortLatest = abort
  recognition.addEventListener('start', () => emit({ type: 'start', transcript }))
  recognition.addEventListener('result', (event) => {
    if (!active || !('results' in event) || !isArrayLike(event.results)) return
    const text = Array.from(event.results)
      .flatMap((result) => {
        const first = isArrayLike(result) ? result[0] : undefined
        return first &&
          typeof first === 'object' &&
          'transcript' in first &&
          typeof first.transcript === 'string'
          ? [first.transcript]
          : []
      })
      .join(' ')
      .trim()
    if (text !== transcript) {
      transcript = text
      emit({ type: 'transcript', transcript })
    }
  })
  recognition.addEventListener('end', () => terminal({ type: 'end', transcript }))
  recognition.addEventListener('error', (event) => {
    const error = 'error' in event && typeof event.error === 'string' ? event.error : ''
    const message =
      'message' in event && typeof event.message === 'string' ? event.message : ''
    if (error === 'no-speech') {
      terminal({ type: 'end', transcript })
      return
    }
    const codes: Record<string, SpeechErrorCode> = {
      'not-allowed': 'not-allowed',
      'service-not-allowed': 'service-not-allowed',
      'language-not-supported': 'language-not-supported',
      'audio-capture': 'audio-capture',
      aborted: 'interrupted',
      network: 'network',
    }
    if (error === 'not-allowed' || error === 'service-not-allowed') denied = true
    terminal({
      type: 'error',
      transcript,
      error: codes[error] ?? 'unknown',
      message,
    })
  })
  try {
    recognition.start()
  } catch (error) {
    abort()
    throw error
  }
  return {
    stop: () => {
      if (active) recognition.stop()
    },
    abort,
  }
}
export const Speech = Object.freeze({
  isAvailable: (): boolean => !!constructor(),
  getPermissions: () => permissions(false),
  requestPermissions: () => permissions(true),
  start,
})
