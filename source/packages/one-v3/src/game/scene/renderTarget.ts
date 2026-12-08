import { AssetStore, type AssetOptions } from '../assets'
import type { Vec2Tuple } from '../math'

export type RenderTargetOptions = {
  size?: Vec2Tuple
  scale?: number
  hdr?: boolean
  depth?: boolean
  mipmaps?: boolean
}

type TargetDescriptor = Required<Omit<RenderTargetOptions, 'size'>> & { size?: Vec2Tuple }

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
    ...asset
  } = options
  if (!Number.isFinite(scale) || scale <= 0)
    throw new RangeError('Scene.renderTarget scale must be positive and finite')
  if (size && !size.every((axis) => Number.isSafeInteger(axis) && axis > 0))
    throw new RangeError('Scene.renderTarget size must be positive whole pixels')
  return renderTargetStore.register(
    { size: size && [size[0], size[1]], scale, hdr, depth, mipmaps },
    asset,
  )
}
