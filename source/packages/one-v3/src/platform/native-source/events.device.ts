import { listenToDeviceEvent } from '@one/runtime/native/device-events'
import { callNativeSource } from './index.native'
import { decodeNativeSourceCallback } from './wire.native'
import type { NativeSourceStructs, NativeSourceWire } from './wire.native'

export function subscribeNativeSourceEvent(
  module: string,
  event: string,
  listener: (...args: unknown[]) => void,
  contractHash: string,
  payloadWires: (NativeSourceWire | null)[],
  structs: NativeSourceStructs,
): () => void {
  if (typeof listener !== 'function') {
    throw new TypeError(`native event ${module}.${event} needs a listener function`)
  }
  const channel = `OneNativeSource.${module}.${event}`
  const detach = listenToDeviceEvent(channel, (args: unknown) => {
    if (!Array.isArray(args))
      throw new TypeError(`native event ${module}.${event} needs an array`)
    listener(...decodeNativeSourceCallback(args, payloadWires, structs, event))
  })
  // listen first so nothing the subscription registers can be lost, then
  // hand the native closure to the author's subscribe method. a rejected
  // subscribe (a stale binary, an unlinked module) surfaces the same way
  // any rejected native call does.
  callNativeSource(module, event, [], contractHash)
  return () => {
    detach()
  }
}
