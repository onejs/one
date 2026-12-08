import { createNativeHybrid, prepareNativeHybrid } from '../nativeHybrid'
import { createNativeImagePicker } from './nativeImagePicker'
import type { OneImagePicker } from '../specs/OneImagePicker.nitro'

function isImagePicker(value: unknown): value is OneImagePicker {
  return (
    value != null &&
    typeof value === 'object' &&
    'name' in value &&
    value.name === 'OneImagePicker'
  )
}

let hybrid: OneImagePicker | undefined
export const ImagePicker = createNativeImagePicker(
  () => (hybrid ??= createNativeHybrid('OneImagePicker', isImagePicker)),
  () => (hybrid ? Promise.resolve() : prepareNativeHybrid('OneImagePicker')),
)
