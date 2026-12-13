import { callAndroidService } from '../androidService'
import type { ImageTransformResult } from './contracts'
import type { ImageManipulatorOptions } from './index.native'

export type {
  ImageCrop,
  OneImageFlip as ImageFlip,
  OneImageFormat as ImageFormat,
  ImageResize,
  ImageTransformResult,
} from './contracts'
export type { ImageManipulatorOptions }

function transform(
  uri: string,
  options: ImageManipulatorOptions = {},
): Promise<ImageTransformResult> {
  if (
    options.flip != null &&
    options.flip !== 'horizontal' &&
    options.flip !== 'vertical'
  )
    throw new Error("ImageManipulator.transform: flip must be 'horizontal' or 'vertical'")
  return callAndroidService('ImageManipulator', 'transform', {
    uri,
    options: { ...options, format: options.format ?? 'jpeg' },
  })
}

export const ImageManipulator = Object.freeze({ transform })
