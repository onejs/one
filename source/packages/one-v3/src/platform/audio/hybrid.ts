import { NitroModules } from 'react-native-nitro-modules'
import { prepareNativeHybrid } from '../nativeHybrid'
import type { OneAudio } from '../specs/OneAudio.nitro'

// one cached hybrid shared by the singleton functions and the player
// instances, so all audio state lives on one native module.
let hybrid: OneAudio | undefined

export function audioNative(): OneAudio {
  hybrid ??= NitroModules.createHybridObject<OneAudio>('OneAudio')
  return hybrid
}

export function withAudioNative<T>(run: (driver: OneAudio) => Promise<T>): Promise<T> {
  if (hybrid) return run(hybrid)
  return prepareNativeHybrid('OneAudio').then(() => run(audioNative()))
}
