import { emitDeviceEvent } from '../native/device-events'

declare global {
  function __peachCall(
    op: 'androidNativeSourceCall',
    request: number,
    args: string,
  ): boolean
  var peachAndroidNativeSourceReply: (
    request: number,
    value: string | null,
    error: string | null,
  ) => void
  var peachAndroidNativeSourceEvent: (channel: string, args: string) => void
  var peachAndroidNativeSourcesDetached: () => void
}

const pending = new Map<
  number,
  { resolve(value: string): void; reject(error: Error): void }
>()
let nextRequest = 0

globalThis.peachAndroidNativeSourceReply = (request, value, error) => {
  const reply = pending.get(request)
  pending.delete(request)
  if (value !== null) reply?.resolve(value)
  else
    reply?.reject(
      new Error(error ?? 'E_NATIVE_SOURCE: Missing Android native source result'),
    )
}

globalThis.peachAndroidNativeSourceEvent = (channel, args) => {
  emitDeviceEvent(channel, JSON.parse(args))
}

globalThis.peachAndroidNativeSourcesDetached = () => {
  for (const reply of pending.values()) {
    reply.reject(new Error('E_NATIVE_SOURCE: Android activity detached'))
  }
  pending.clear()
}

export function createNativeSourceDriver() {
  return {
    call(
      module: string,
      method: string,
      args: string,
      contractHash: string,
    ): Promise<string> {
      const request = ++nextRequest
      const payload = JSON.stringify([module, method, args, contractHash])
      return new Promise((resolve, reject) => {
        if (__peachCall('androidNativeSourceCall', request, payload)) {
          pending.set(request, { resolve, reject })
        } else {
          reject(new Error('E_NATIVE_SOURCE: No Android native source registry'))
        }
      })
    },
  }
}
