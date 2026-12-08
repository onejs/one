import {
  createNativeService,
  hasNativeService,
  prepareNativeService,
} from '../serviceDriver.native'
import { createNativeImagePicker } from './nativeImagePicker'
import type { OneImagePicker } from '../specs/OneImagePicker.nitro'

export type * from './types'

let hybrid: OneImagePicker | null | undefined

export const ImagePicker = createNativeImagePicker(
  (verb) => {
    if (hybrid === undefined) {
      hybrid = hasNativeService('OneImagePicker')
        ? createNativeService<OneImagePicker>('OneImagePicker')
        : null
    }
    if (!hybrid) {
      throw new Error(`ImagePicker.${verb} needs a native build`)
    }
    return hybrid
  },
  () =>
    hybrid !== undefined ? Promise.resolve() : prepareNativeService('OneImagePicker'),
)
