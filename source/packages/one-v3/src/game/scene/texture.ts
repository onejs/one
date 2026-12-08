import tgpu, { type TgpuSlot } from 'typegpu'
import * as d from 'typegpu/data'
import { AssetStore, type AssetOptions } from '../assets'

type TextureKind = '2d' | 'cube' | '3d'
type TextureFormats = {
  '2d': ReturnType<typeof d.texture2d>
  cube: ReturnType<typeof d.textureCube>
  '3d': ReturnType<typeof d.texture3d>
}

export type TextureSlot<K extends TextureKind = TextureKind> = {
  readonly kind: K
  readonly texture: TgpuSlot<d.InferGPU<TextureFormats[K]>>
  readonly sampler: TgpuSlot<d.InferGPU<d.WgslSampler>>
}

export type TextureBinding = {
  readonly slot: { [K in TextureKind]: TextureSlot<K> }[TextureKind]
  readonly texture: number
}

export type TextureSource =
  | string
  | Uint8Array<ArrayBuffer>
  | ImageBitmap
  | { width: number; height: number; depth?: number; data: Uint8Array<ArrayBuffer> }

export type TextureOptions = {
  kind?: TextureKind
  colorSpace?: 'linear' | 'srgb'
  mipmaps?: boolean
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

export function textureSlot(kind?: '2d'): TextureSlot<'2d'>
export function textureSlot<K extends TextureKind>(kind: K): TextureSlot<K>
export function textureSlot(kind?: TextureKind): TextureBinding['slot']
export function textureSlot(kind: TextureKind = '2d') {
  return Object.freeze({ kind, texture: tgpu.slot(), sampler: tgpu.slot() })
}

type TextureAsset = {
  source: Exclude<TextureSource, string | Uint8Array>
  options: TextureOptions
}

function isImageBitmap(value: unknown): value is ImageBitmap {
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
    'data' in source ? source.data.byteLength : source.width * source.height * 4,
  true,
)

export function texture(
  source: TextureSource | (() => Promise<TextureSource>),
  options: TextureOptions & AssetOptions = {},
): number {
  const { kind, colorSpace, mipmaps, sampler, ...asset } = options
  const layout = { kind, colorSpace, mipmaps, sampler: sampler && { ...sampler } }
  const prepare = (image: TextureAsset['source']): TextureAsset => {
    const { width, height } = image
    const depth = 'data' in image ? (image.depth ?? 1) : 1
    if (
      ![width, height, depth].every(
        (value) => Number.isSafeInteger(value) && value > 0,
      ) ||
      (kind === 'cube'
        ? width !== height || depth !== 6
        : kind !== '3d' && depth !== 1) ||
      ('data' in image && image.data.byteLength !== width * height * depth * 4)
    ) {
      throw new RangeError(
        'Scene.texture needs tightly packed RGBA8 pixels matching its dimensions',
      )
    }
    return { source: image, options: layout }
  }
  if (typeof source === 'object' && ('data' in source || isImageBitmap(source)))
    return textureStore.register(prepare(source), asset)
  return textureStore.register(async () => {
    const image = typeof source === 'function' ? await source() : source
    if (typeof image === 'object' && ('data' in image || isImageBitmap(image)))
      return prepare(image)
    const { decodeTexture } = await import('./textureDecode')
    if (typeof image !== 'string') return prepare(await decodeTexture(image))
    const response = await fetch(image)
    if (!response.ok)
      throw new Error(`Scene.texture could not fetch ${image} (${response.status})`)
    return prepare(await decodeTexture(new Uint8Array(await response.arrayBuffer())))
  }, asset)
}
