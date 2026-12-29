import { createNativeSourceDriver } from '@one/runtime/android/native-source-driver'
import { listenToDeviceService } from './deviceService'
import { rethrowNativeError } from './nativeError'
import type { SchemeSetting } from './color/schemeStore'

type Reply<T> = { value: T } | { error: string }

declare global {
  function __peachCall<T>(
    op: 'androidServiceSync',
    service: string,
    method: string,
    options: string,
  ): Reply<T>
}

const driver = createNativeSourceDriver()

let appearance: SchemeSetting | undefined
export function setAndroidAppearance(setting: SchemeSetting) {
  if (setting === appearance) return
  callAndroidServiceSync('Appearance', setting)
  appearance = setting
}

export function callAndroidService<Result>(
  service: string,
  method: string,
  options?: object,
): Promise<Result> {
  return driver
    .call(`@one/${service}`, method, JSON.stringify(options ?? {}), '')
    .then((value): Result => JSON.parse(value), rethrowNativeError)
}

export function androidListener<Event>(
  service: string,
  isEvent: (event: unknown) => event is Event,
) {
  let listeners = 0
  return (listener: (event: Event) => void) => {
    const stop = listenToDeviceService(service, isEvent, listener)
    if (++listeners === 1) void callAndroidService(service, 'listen')
    let active = true
    return () => {
      if (!active) return
      active = false
      stop()
      if (--listeners === 0) void callAndroidService(service, 'unlisten')
    }
  }
}

// runs on the JS thread; for calls the iOS API answers synchronously
export function callAndroidServiceSync<Result>(
  service: string,
  method: string,
  options?: object,
): Result {
  const reply = __peachCall<Result>(
    'androidServiceSync',
    service,
    method,
    JSON.stringify(options ?? {}),
  )
  if ('error' in reply) rethrowNativeError(new Error(reply.error))
  return reply.value
}
