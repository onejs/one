import type {
  OneImageFormat,
  OneImageFlip,
  ImageCrop,
  ImageResize,
  ImageTransformOptions,
  ImageTransformResult,
} from '../image-manipulator/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneImageManipulator extends HybridObject<{
  ios: 'swift'
  android: 'kotlin'
}> {
  transform(uri: string, options: ImageTransformOptions): Promise<ImageTransformResult>
}
