import { listenToDeviceService, type DeviceServiceCall } from '../deviceService'
import type {
  SpeechErrorCode,
  SpeechEvent,
  SpeechPermissionResponse,
  SpeechSession,
  SpeechStartOptions,
} from './types'

const errorCodes = new Set<unknown>([
  'not-allowed',
  'service-not-allowed',
  'language-not-supported',
  'audio-capture',
  'interrupted',
  'network',
  'busy',
  'unknown',
] satisfies SpeechErrorCode[])

function isSpeechEvent(value: unknown): value is SpeechEvent {
  return (
    value !== null &&
    typeof value === 'object' &&
    'type' in value &&
    (value.type === 'start' ||
      value.type === 'transcript' ||
      value.type === 'end' ||
      value.type === 'error') &&
    'transcript' in value &&
    typeof value.transcript === 'string' &&
    (!('error' in value) || errorCodes.has(value.error)) &&
    (!('message' in value) || typeof value.message === 'string')
  )
}

export function createDeviceSpeech(call: DeviceServiceCall, isAvailable: () => boolean) {
  let latest = 0
  let abortCurrent: (() => void) | undefined

  function start(
    options: SpeechStartOptions,
    onEvent: (event: SpeechEvent) => void,
  ): SpeechSession {
    if (typeof onEvent !== 'function')
      throw new TypeError('Speech.start: onEvent must be a function')
    abortCurrent?.()
    const id = ++latest
    let active = true
    const detach = listenToDeviceService(`speech/${id}`, isSpeechEvent, (event) => {
      if (event.type === 'end' || event.type === 'error') finish()
      onEvent(event)
    })
    function finish() {
      active = false
      abortCurrent = undefined
      detach()
    }
    function fail(error: Error) {
      if (!active) return
      finish()
      onEvent({ type: 'error', transcript: '', error: 'unknown', message: error.message })
    }
    function abort() {
      if (!active) return
      finish()
      void call('Speech', 'abort', { id }).catch(() => {})
    }
    abortCurrent = abort
    void call('Speech', 'start', { ...options, id }).catch(fail)
    return {
      stop() {
        if (active) void call('Speech', 'stop', { id }).catch(fail)
      },
      abort,
    }
  }

  return Object.freeze({
    isAvailable,
    getPermissions: () => call<SpeechPermissionResponse>('Speech', 'getPermissions'),
    requestPermissions: () =>
      call<SpeechPermissionResponse>('Speech', 'requestPermissions'),
    start,
  })
}
