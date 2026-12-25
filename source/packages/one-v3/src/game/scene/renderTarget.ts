import { AssetStore, type AssetOptions } from '../assets'
import type { Vec2Tuple } from '../math'
import type { TextureFormat } from './texture'

export type RenderTargetOptions = {
  size?: Vec2Tuple
  scale?: number
  hdr?: boolean
  depth?: boolean
  mipmaps?: boolean
  format?: TextureFormat
}

type TargetDescriptor = Required<Omit<RenderTargetOptions, 'size' | 'format'>> &
  Pick<RenderTargetOptions, 'size' | 'format'>

export const renderTargetStore = /* @__PURE__ */ new AssetStore<TargetDescriptor>(
  'renderTarget',
  () => 32,
  true,
)

export function renderTarget(options: RenderTargetOptions & AssetOptions = {}): number {
  const {
    size,
    scale = 1,
    hdr = false,
    depth = true,
    mipmaps = false,
    format,
    ...asset
  } = options
  if (!Number.isFinite(scale) || scale <= 0)
    throw new RangeError('Scene.renderTarget scale must be positive and finite')
  if (size && !size.every((axis) => Number.isSafeInteger(axis) && axis > 0))
    throw new RangeError('Scene.renderTarget size must be positive whole pixels')
  if (mipmaps && format && format !== 'rgba8unorm' && format !== 'rgba16float')
    throw new RangeError(`Scene.renderTarget cannot make mipmaps of ${format}`)
  return renderTargetStore.register(
    { size: size && [size[0], size[1]], scale, hdr, depth, mipmaps, format },
    asset,
  )
}
