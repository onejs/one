import tgpu from 'typegpu'
import * as d from 'typegpu/data'
import { mesh, Model, registerMaterial, type MaterialOptions } from './components'
import { box } from './geometry'
import type { AssetOptions } from '../assets'
import type { Vec4Tuple } from '../math'
import type { TgpuFn } from 'typegpu'

type SurfaceOptions = Omit<MaterialOptions, 'alpha' | 'depthWrite' | 'shading'>
type WaterOptions = SurfaceOptions & { liquid?: TgpuFn }
type OceanOptions = WaterOptions & { ocean?: TgpuFn }
type VolumeOptions = Pick<SurfaceOptions, 'color' | 'doubleSided' | 'sort' | 'vertex'> & {
  alpha?: 'blend' | 'premultiplied' | 'add'
  volume: TgpuFn
}
export type DecalOptions = Omit<
  MaterialOptions,
  'depthWrite' | 'doubleSided' | 'transmission'
> & {
  /** cosine cutoff where decals fade out on steep surfaces relative to box +Y (0..0.95). default 0.35 */
  angleFade?: number
  /** normalized fade border near the decal box faces (0..0.5). default 0.08 */
  edgeFade?: number
}

const liquidArgs: [d.Vec4f, d.Vec3f, d.Vec3f, d.Vec3f, d.F32, d.F32] = [
  d.vec4f,
  d.vec3f,
  d.vec3f,
  d.vec3f,
  d.f32,
  d.f32,
]
const oceanArgs: [d.Vec3f, d.F32] = [d.vec3f, d.f32]
const volumeArgs = [d.vec4f, d.vec3f, d.vec3f, d.f32] as const

const clearWater = /* @__PURE__ */ tgpu.fn(
  liquidArgs,
  d.vec4f,
)`(color, world, normal, view, time, depth) { return color; }`
const openWater = /* @__PURE__ */ tgpu.fn(
  oceanArgs,
  d.vec3f,
)`(world, time) { return vec3f(1.0, 1.0, 0.0); }`

function checkHook(
  hook: TgpuFn,
  args: readonly d.AnyWgslData[],
  result: d.AnyWgslData,
  label: string,
) {
  if (
    hook.shell.returnType !== result ||
    args.length !== hook.shell.argTypes.length ||
    args.some((type, i) => type !== hook.shell.argTypes[i])
  )
    throw new TypeError(
      `Scene.materials.${label} takes (${args.map((type) => type.type).join(', ')}) and returns ${result.type}`,
    )
}

function liquidMaterial(
  { liquid = clearWater, ...surface }: WaterOptions,
  asset: AssetOptions | undefined,
  ocean?: TgpuFn,
) {
  checkHook(liquid, liquidArgs, d.vec4f, 'water liquid hook')
  return registerMaterial(
    {
      color: [0.04, 0.19, 0.24, 1],
      ...surface,
      alpha: 'blend',
      shading: 'unlit',
      depthWrite: false,
    },
    asset,
    undefined,
    { liquid, ocean },
  )
}

export function water(options: WaterOptions = {}, asset?: AssetOptions) {
  return liquidMaterial(options, asset)
}

export function ocean(
  { ocean = openWater, ...options }: OceanOptions = {},
  asset?: AssetOptions,
) {
  checkHook(ocean, oceanArgs, d.vec3f, 'ocean hook')
  return liquidMaterial(options, asset, ocean)
}

export function volume(
  { volume, alpha = 'blend', ...options }: VolumeOptions,
  asset?: AssetOptions,
) {
  checkHook(volume, volumeArgs, d.vec4f, 'volume hook')
  return registerMaterial(
    { ...options, alpha, shading: 'unlit', depthWrite: false },
    asset,
    undefined,
    { volume },
  )
}

/**
 * Oriented-box projected decal material sampling opaque scene depth.
 * Attach to a 1x1x1 unit box via `Scene.Decal({ material })` or `Scene.Instances({ mesh: Scene.decalMesh(), material })`.
 */
export function decal(
  { angleFade = 0.35, edgeFade = 0.08, ...options }: DecalOptions = {},
  asset?: AssetOptions,
) {
  if (!Number.isFinite(angleFade) || angleFade < 0 || angleFade > 0.95)
    throw new RangeError(
      `Scene.materials.decal angleFade must be in [0, 0.95], got ${angleFade}`,
    )
  if (!Number.isFinite(edgeFade) || edgeFade < 0 || edgeFade > 0.5)
    throw new RangeError(
      `Scene.materials.decal edgeFade must be in [0, 0.5], got ${edgeFade}`,
    )
  return registerMaterial(
    {
      alpha: 'blend',
      shading: 'lit',
      ...options,
      depthWrite: false,
      doubleSided: false,
    },
    asset,
    undefined,
    { decal: { angleFade, edgeFade } },
  )
}

let sharedDecalBox: number | undefined

/** Shared 1x1x1 unit box mesh used by `Scene.Decal` and instanced decal batches. */
export function decalMesh(): number {
  return (sharedDecalBox ??= mesh(box({ size: [1, 1, 1] })))
}

/** Spawns a projected decal volume on an entity with `Scene.Transform`. */
export function Decal(options: {
  material: number
  color?: Vec4Tuple
  emissive?: number
  custom?: Vec4Tuple
}) {
  return Model({
    mesh: decalMesh(),
    material: options.material,
    color: options.color,
    emissive: options.emissive,
    custom: options.custom,
  })
}
