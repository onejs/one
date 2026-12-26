import tgpu, { type TgpuSlot } from 'typegpu'
import * as d from 'typegpu/data'
import { AssetStore, type AssetOptions } from '../assets'
import type { BlockImage } from './ktx2'

type TextureKind = '2d' | 'cube' | '3d'
type TextureFormats = {
  '2d': ReturnType<typeof d.texture2d>
  cube: ReturnType<typeof d.textureCube>
  '3d': ReturnType<typeof d.texture3d>
}

/** formats a compute kernel can write; the float32 and uint formats are read with textureLoad */
export type TextureFormat =
  | 'rgba8unorm'
  | 'rgba16float'
  | 'r32float'
  | 'rgba32float'
  | 'r32uint'

export const texelBytes = {
  rgba8unorm: 4,
  rgba16float: 8,
  r32float: 4,
  rgba32float: 16,
  r32uint: 4,
}

/** a format textureSample can read; the others are read with textureLoad */
export const filterable = (format?: TextureFormat) =>
  !format || format === 'rgba8unorm' || format === 'rgba16float'

export type TextureSlot<K extends TextureKind = TextureKind> = {
  readonly kind: K
  readonly access: 'read' | 'write'
  readonly format?: TextureFormat
  readonly texture: TgpuSlot<d.InferGPU<TextureFormats[K]>>
  readonly sampler: TgpuSlot<d.InferGPU<d.WgslSampler>>
}

type SlotOptions = { access?: 'read' | 'write'; format?: TextureFormat }

export type TextureBinding = {
  readonly slot: { [K in TextureKind]: TextureSlot<K> }[TextureKind]
  readonly texture: number
}

/** an address or the bytes of an image or KTX2 file, or an image already read */
export type TextureSource =
  | string
  | Uint8Array<ArrayBuffer>
  | ImageBitmap
  | { width: number; height: number; depth?: number; data?: ArrayBufferView<ArrayBuffer> }

export type TextureOptions = {
  kind?: TextureKind
  colorSpace?: 'linear' | 'srgb'
  mipmaps?: boolean
  /** storage format, which also lets Scene.compute write the texture */
  format?: TextureFormat
  sampler?: Pick<
    GPUSamplerDescriptor,
    | 'addressModeU'
    | 'addressModeV'
    | 'addressModeW'
    | 'magFilter'
    | 'minFilter'
    | 'mipmapFilter'
  >
}

export function textureSlot(kind?: '2d', options?: SlotOptions): TextureSlot<'2d'>
export function textureSlot<K extends TextureKind>(
  kind: K,
  options?: SlotOptions,
): TextureSlot<K>
export function textureSlot(
  kind?: TextureKind,
  options?: SlotOptions,
): TextureBinding['slot']
export function textureSlot(
  kind: TextureKind = '2d',
  { access = 'read', format }: SlotOptions = {},
) {
  if (access === 'write' && (!format || kind === 'cube'))
    throw new TypeError('Scene.textureSlot writes a 2d or 3d texture of a given format')
  return Object.freeze({
    kind,
    access,
    ...(format && { format }),
    texture: tgpu.slot(),
    sampler: tgpu.slot(),
  })
}

type TextureAsset = {
  source: Exclude<TextureSource, string | Uint8Array> | BlockImage
  options: TextureOptions
}

export function isImageBitmap(value: unknown): value is ImageBitmap {
  return (
    typeof value === 'object' &&
    value !== null &&
    !('data' in value) &&
    'width' in value &&
    'height' in value &&
    'close' in value &&
    typeof value.close === 'function'
  )
}

export const textureStore = /* @__PURE__ */ new AssetStore<TextureAsset>(
  'texture',
  ({ source }) =>
    'levels' in source
      ? source.levels.reduce((bytes, level) => bytes + level.byteLength, 0)
      : 'data' in source && source.data
        ? source.data.byteLength
        : source.width * source.height * 4,
  true,
)

export function texture(
  source: TextureSource | (() => Promise<TextureSource>),
  options: TextureOptions & AssetOptions = {},
): number {
  const { kind, colorSpace, mipmaps, format, sampler, ...asset } = options
  const layout = { kind, colorSpace, mipmaps, format, sampler: sampler && { ...sampler } }
  if (format && (kind === 'cube' || colorSpace === 'srgb' || mipmaps))
    throw new TypeError(
      'Scene.texture with a format is a linear 2d or 3d texture without mipmaps',
    )
  const prepare = (image: TextureAsset['source']): TextureAsset => {
    const { width, height } = image
    const depth = 'depth' in image ? (image.depth ?? 1) : 1
    if (
      ![width, height, depth].every(
        (value) => Number.isSafeInteger(value) && value > 0,
      ) ||
      (kind === 'cube'
        ? width !== height || depth !== 6
        : kind !== '3d' && depth !== 1) ||
      ((kind === '3d' || format === 'r32uint') && isImageBitmap(image)) ||
      ('data' in image &&
        image.data &&
        image.data.byteLength !==
          width * height * depth * texelBytes[format ?? 'rgba8unorm'])
    ) {
      throw new RangeError(
        'Scene.texture needs tightly packed pixels matching its dimensions and format',
      )
    }
    return { source: image, options: layout }
  }
  if (typeof source === 'object' && !(source instanceof Uint8Array))
    return textureStore.register(prepare(source), asset)
  return textureStore.register(async () => {
    const image = typeof source === 'function' ? await source() : source
    if (typeof image === 'object' && !(image instanceof Uint8Array)) return prepare(image)
    const { decodeTexture } = await import('./textureDecode')
    if (typeof image !== 'string') return prepare(await decodeTexture(image))
    const response = await fetch(image)
    if (!response.ok)
      throw new Error(`Scene.texture could not fetch ${image} (${response.status})`)
    return prepare(await decodeTexture(new Uint8Array(await response.arrayBuffer())))
  }, asset)
}
