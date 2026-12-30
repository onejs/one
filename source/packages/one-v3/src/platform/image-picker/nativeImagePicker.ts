import { ImagePickerPermissionError } from '../errors'
import { rethrowNativeError } from '../nativeError'
import { resolveCameraOptions, resolveImagePickerOptions } from './options'
import type {
  ImagePickerNativeResult,
  OneImagePicker,
} from '../specs/OneImagePicker.nitro'
import type {
  ImagePickerOptions,
  ImagePickerPermissionResponse,
  ImagePickerResult,
} from './types'

function toResult(result: ImagePickerNativeResult): ImagePickerResult {
  if (result.canceled) return { canceled: true, assets: null }
  if (!result.assets) {
    throw new Error('ImagePicker: native returned a pick without assets')
  }
  return { canceled: false, assets: result.assets }
}

type ImagePickerBackend = Pick<
  OneImagePicker,
  'launchLibrary' | 'launchCamera' | 'getCameraPermissions' | 'requestCameraPermissions'
>

export function createNativeImagePicker(
  native: (verb: string) => ImagePickerBackend,
  prepare?: () => Promise<void>,
) {
  function ready<T>(
    verb: string,
    run: (driver: ImagePickerBackend) => Promise<T>,
  ): Promise<T> {
    if (!prepare) return run(native(verb))
    return prepare().then(() => run(native(verb)))
  }

  // option errors stay synchronous; native owns the one in-flight picker.
  function launchLibrary(options: ImagePickerOptions = {}): Promise<ImagePickerResult> {
    const resolved = resolveImagePickerOptions(options)
    return ready('launchLibrary', (driver) => driver.launchLibrary(resolved)).then(
      toResult,
      rethrowNativeError,
    )
  }

  function launchCamera(options: ImagePickerOptions = {}): Promise<ImagePickerResult> {
    const resolved = resolveCameraOptions(options)
    return ready('launchCamera', (driver) => driver.launchCamera(resolved)).then(
      toResult,
      rethrowNativeError,
    )
  }

  async function getCameraPermissions(): Promise<ImagePickerPermissionResponse> {
    return ready('getCameraPermissions', (driver) => driver.getCameraPermissions())
  }

  async function requestCameraPermissions(): Promise<ImagePickerPermissionResponse> {
    return ready('requestCameraPermissions', (driver) =>
      driver.requestCameraPermissions(),
    ).catch(rethrowNativeError)
  }

  return Object.freeze({
    PermissionError: ImagePickerPermissionError,
    launchLibrary,
    launchCamera,
    getCameraPermissions,
    requestCameraPermissions,
  })
}
