import { createNativeHybrid, prepareNativeHybrid } from '../nativeHybrid'
import type { OneAudio } from '../specs/OneAudio.nitro'

let hybrid: OneAudio | undefined

function isAudioDriver(value: unknown): value is OneAudio {
  return (
    value != null &&
    typeof value === 'object' &&
    'name' in value &&
    value.name === 'OneAudio'
  )
}

export function audioNative(): OneAudio {
  return (hybrid ??= createNativeHybrid('OneAudio', isAudioDriver))
}

export function withAudioNative<T>(run: (driver: OneAudio) => Promise<T>): Promise<T> {
  if (hybrid) return run(hybrid)
  return prepareNativeHybrid('OneAudio').then(() => run(audioNative()))
}
