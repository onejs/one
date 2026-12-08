import { createNativeService, prepareNativeService } from '../serviceDriver.native'
import { createNativeSpeech } from './createNativeSpeech'
import type { OneSpeech } from '../specs/OneSpeech.nitro'

export type * from './types'

let hybrid: OneSpeech | undefined
export const Speech = createNativeSpeech(
  () => (hybrid ??= createNativeService<OneSpeech>('OneSpeech')),
  () => (hybrid ? Promise.resolve() : prepareNativeService('OneSpeech')),
)
