import { GlobalTransform } from '../scene/components'
import { Listener, Source, type AudioOutput } from './contract'
import type { NativeWorld } from '../nativeStorage'
import type { World } from '../world'

interface NativeAudio {
  (op: 0, id: number, bytes?: ArrayBuffer): void
  (op: 1 | 2, values: Float32Array): void
  (op: 3): void
}

declare global {
  var __peachWorldAudio:
    | ((world: NativeWorld, layout: Uint32Array) => NativeAudio)
    | undefined
}

export function createOutput(world: World): AudioOutput | undefined {
  // hosted iOS previews run in a worker without the device audio mixer.
  if (!globalThis.__peachWorldAudio) return
  const nativeWorld = world.nativeWorld
  if (!nativeWorld) throw new Error('one/game audio needs native world storage')
  const call = globalThis.__peachWorldAudio(
    nativeWorld,
    new Uint32Array([Source.id, Listener.id, GlobalTransform.id]),
  )
  return {
    pending: [],
    setClip(id, bytes) {
      call(0, id, bytes)
    },
    setBus(gains) {
      call(1, gains)
    },
    play({ clip, position, volume, pitch, bus }) {
      // the handle is a separate u32 from the float playback parameters
      const data = new Float32Array(8)
      new Uint32Array(data.buffer)[0] = clip
      data.set([volume, pitch, bus, Number(!!position)], 1)
      if (position) data.set(position, 5)
      call(2, data)
    },
    close() {
      call(3)
    },
  }
}
