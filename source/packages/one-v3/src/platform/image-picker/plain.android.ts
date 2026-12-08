import { callAndroidService } from '../androidService'
import { createNativeImagePicker } from './nativeImagePicker'
import type { ImagePickerNativeResult } from '../specs/OneImagePicker.nitro'
import type { ResolvedImagePickerOptions } from './options'
import type { ImagePickerPermissionResponse } from './types'

function pick(
  method: 'launchLibrary' | 'launchCamera',
  options: ResolvedImagePickerOptions,
) {
  return callAndroidService<ImagePickerNativeResult>('Media', method, options)
}

export const ImagePicker = createNativeImagePicker(() => ({
  launchLibrary: (options) => pick('launchLibrary', options),
  launchCamera: (options) => pick('launchCamera', options),
  getCameraPermissions: () =>
    callAndroidService<ImagePickerPermissionResponse>('Media', 'getCameraPermissions'),
  requestCameraPermissions: () =>
    callAndroidService<ImagePickerPermissionResponse>(
      'Media',
      'requestCameraPermissions',
    ),
}))
