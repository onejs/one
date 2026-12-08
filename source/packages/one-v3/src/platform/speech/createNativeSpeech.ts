import { rethrowNativeError } from '../nativeError'
import type { OneSpeech } from '../specs/OneSpeech.nitro'
import type {
  SpeechEvent,
  SpeechPermissionResponse,
  SpeechSession,
  SpeechStartOptions,
} from './types'

type Driver = Pick<
  OneSpeech,
  'isAvailable' | 'getPermissions' | 'requestPermissions' | 'start' | 'stop' | 'abort'
>

export function createNativeSpeech(native: () => Driver, prepare?: () => Promise<void>) {
  // native runs one session at a time, so a handle reaches it only while its
  // session is the latest one started.
  let latest = 0

  function ready<T>(run: (driver: Driver) => Promise<T>): Promise<T> {
    if (!prepare) return run(native()).catch(rethrowNativeError)
    return prepare()
      .then(() => run(native()))
      .catch(rethrowNativeError)
  }

  function start(
    options: SpeechStartOptions,
    onEvent: (event: SpeechEvent) => void,
  ): SpeechSession {
    if (typeof onEvent !== 'function') {
      throw new TypeError('Speech.start: onEvent must be a function')
    }
    const session = ++latest
    native().start(options, onEvent)
    return {
      stop: () => {
        if (session === latest) native().stop()
      },
      abort: () => {
        if (session === latest) native().abort()
      },
    }
  }

  return Object.freeze({
    isAvailable: (): boolean => native().isAvailable(),
    getPermissions: (): Promise<SpeechPermissionResponse> =>
      ready((driver) => driver.getPermissions()),
    requestPermissions: (): Promise<SpeechPermissionResponse> =>
      ready((driver) => driver.requestPermissions()),
    start,
  })
}
