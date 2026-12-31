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

/** an external image or surface WebGPU can copy straight into a 2D texture */
export type TextureExternalImage =
  | ImageBitmap
  | HTMLCanvasElement
  | OffscreenCanvas
  | HTMLVideoElement

/** an address or the bytes of an image or KTX2 file, or an image already read */
export type TextureSource =
  | string
  | Uint8Array<ArrayBuffer>
  | TextureExternalImage
  | { width: number; height: number; depth?: number; data?: ArrayBufferView<ArrayBuffer> }

/** pixels or a live image surface written into an existing 2D Scene.texture */
export type TextureWriteSource =
  | TextureExternalImage
  | { width: number; height: number; data: ArrayBufferView<ArrayBuffer> }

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

export function isExternalImage(value: unknown): value is TextureExternalImage {
  if (typeof value !== 'object' || value === null || 'data' in value || 'levels' in value)
    return false
  if ('videoWidth' in value && 'videoHeight' in value) return true
  if (!('width' in value && 'height' in value)) return false
  if ('close' in value && typeof value.close === 'function') return true
  if ('getContext' in value && typeof value.getContext === 'function') return true
  return false
}

export function textureDimensions(
  source: Exclude<TextureSource, string | Uint8Array> | BlockImage,
): { width: number; height: number } {
  if ('videoWidth' in source && 'videoHeight' in source) {
    return { width: source.videoWidth, height: source.videoHeight }
  }
  return { width: source.width, height: source.height }
}

/** notify active GPU texture caches when writeTexture updates a texture asset */
export const textureGpu = {
  flush: new Set<(id: number, source: TextureWriteSource) => void>(),
}

// images this module decoded from bytes, and so has to close.
const decoded = new WeakSet<TextureAsset['source']>()

// perf: WebKit keeps a dropped bitmap's pixels until it next collects. Home Rally decodes two
// pictures for every scene it opens, which left about 25 MB behind each time.
function closeDecoded(source: TextureAsset['source']) {
  if (decoded.delete(source) && isImageBitmap(source)) source.close()
}

export const textureStore = /* @__PURE__ */ new AssetStore<TextureAsset>(
  'texture',
  ({ source }) => {
    if ('levels' in source)
      return source.levels.reduce((bytes, level) => bytes + level.byteLength, 0)
    if ('data' in source && source.data) return source.data.byteLength
    const { width, height } = textureDimensions(source)
    return width * height * 4
  },
  true,
)

function validateTextureSource(
  image: TextureAsset['source'],
  options: TextureOptions,
  caller = 'Scene.texture',
): void {
  const { kind, format } = options
  const { width, height } = textureDimensions(image)
  const depth = 'depth' in image ? (image.depth ?? 1) : 1
  if (
    ![width, height, depth].every((value) => Number.isSafeInteger(value) && value > 0) ||
    (kind === 'cube' ? width !== height || depth !== 6 : kind !== '3d' && depth !== 1) ||
    ((kind === '3d' || format === 'r32uint') && isExternalImage(image)) ||
    ('data' in image &&
      image.data &&
      image.data.byteLength !==
        width * height * depth * texelBytes[format ?? 'rgba8unorm'])
  ) {
    throw new RangeError(
      `${caller} needs tightly packed pixels matching its dimensions and format`,
    )
  }
}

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
    validateTextureSource(image, layout)
    return { source: image, options: layout }
  }
  const decode = async (bytes: Uint8Array<ArrayBuffer>) => {
    const { decodeTexture } = await import('./textureDecode')
    const image = await decodeTexture(bytes)
    decoded.add(image)
    return prepare(image)
  }
  if (typeof source === 'object' && !(source instanceof Uint8Array))
    return textureStore.register(prepare(source), asset)
  const load = async () => {
    const image = typeof source === 'function' ? await source() : source
    if (image instanceof Uint8Array) return decode(image)
    if (typeof image === 'object') return prepare(image)
    const response = await fetch(image)
    if (!response.ok)
      throw new Error(`Scene.texture could not fetch ${image} (${response.status})`)
    return decode(new Uint8Array(await response.arrayBuffer()))
  }
  return textureStore.register(load, {
    ...asset,
    onDrop: (dropped) => closeDecoded(dropped.source),
  })
}

/** writes fresh pixels or a live canvas/video/ImageBitmap into an existing 2D Scene.texture */
export function writeTexture(id: number, source: TextureWriteSource): void {
  const asset = textureStore.get(id)
  if (!asset) throw new RangeError('Scene.writeTexture requires a loaded texture asset')
  if ('levels' in asset.source || (asset.options.kind ?? '2d') !== '2d')
    throw new TypeError('Scene.writeTexture writes uncompressed 2d textures only')
  validateTextureSource(source, asset.options, 'Scene.writeTexture')
  const previous = asset.source
  asset.source = source
  for (const flush of textureGpu.flush) flush(id, source)
  if (previous !== source) closeDecoded(previous)
}
