import { listenToDeviceEvent } from '@one/runtime/native/device-events'

export type DeviceServiceCall = <Result>(
  service: string,
  method: string,
  options?: object,
) => Promise<Result>

export function listenToDeviceService<Event>(
  channel: string,
  isEvent: (value: unknown) => value is Event,
  listener: (event: Event) => void,
): () => void {
  return listenToDeviceEvent(`@one/${channel}`, (event) => {
    if (!isEvent(event)) throw new TypeError(`Invalid native event on ${channel}`)
    listener(event)
  })
}
