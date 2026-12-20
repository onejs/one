import tgpu from 'typegpu'
import * as d from 'typegpu/data'
import { registerMaterial, type MaterialOptions } from './components'
import type { AssetOptions } from '../assets'
import type { TgpuFn } from 'typegpu'

type SurfaceOptions = Omit<MaterialOptions, 'alpha' | 'depthWrite' | 'shading'>
type WaterOptions = SurfaceOptions & { liquid?: TgpuFn }
type OceanOptions = WaterOptions & { ocean?: TgpuFn }
type VolumeOptions = Pick<SurfaceOptions, 'color' | 'doubleSided' | 'sort' | 'vertex'> & {
  alpha?: 'blend' | 'premultiplied' | 'add'
  volume: TgpuFn
}

const liquidArgs = [d.vec4f, d.vec3f, d.vec3f, d.vec3f, d.f32, d.f32] as const
const oceanArgs = [d.vec3f, d.f32] as const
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
