import { gpuDevice } from '../../platform/gpuDevice'
import { transcode } from './ktx2Transcoder'

type Levels = {
  width: number
  height: number
  faces: number
  /** one entry per mip level, with the blocks of every face in it */
  levels: Uint8Array<ArrayBuffer>[]
}

/** null when the file holds no Basis Universal data */
export type Transcode = (
  bytes: Uint8Array<ArrayBuffer>,
  astc: boolean,
) => Levels | null | Promise<Levels | null>

/** an image whose blocks the GPU reads as they are */
export type BlockImage = Omit<Levels, 'faces'> & {
  depth: number
  blocks: 'astc-4x4' | 'bc7-rgba'
}

const identifier = [0xab, 0x4b, 0x54, 0x58, 0x20, 0x32, 0x30, 0xbb]

export const isKtx2 = (bytes: Uint8Array) =>
  identifier.every((byte, i) => bytes[i] === byte)

/** turns Basis Universal data into the block format this GPU has; every WebGPU device has one of the two */
export async function decodeKtx2(bytes: Uint8Array<ArrayBuffer>): Promise<BlockImage> {
  const device = await gpuDevice(navigator.gpu)
  const astc = device?.features.has('texture-compression-astc') ?? false
  if (!astc && !device?.features.has('texture-compression-bc'))
    throw new Error('this GPU has no compressed texture format for KTX2 files')
  const image = await transcode(bytes, astc)
  if (!image)
    throw new Error('Scene.texture reads KTX2 files that hold Basis Universal data')
  const { width, height, faces, levels } = image
  if (width % 4 || height % 4)
    throw new RangeError(
      `a KTX2 texture needs a width and height that divide by 4, not ${width}x${height}`,
    )
  return { width, height, depth: faces, blocks: astc ? 'astc-4x4' : 'bc7-rgba', levels }
}
