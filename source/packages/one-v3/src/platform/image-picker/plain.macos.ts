import { imagePickerNative } from './backend.macos'
import { createNativeImagePicker } from './nativeImagePicker'

export type * from './types'

export const ImagePicker = createNativeImagePicker(imagePickerNative)
