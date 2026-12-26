import * as d from 'typegpu/data'
import { AssetStore, touchAsset, type AssetOptions } from '../assets'
import { assetField, entityField, enumField, renderComponent } from '../world'
import { countBuffers, type BufferBinding } from './buffers'
import type { TextureBinding } from './texture'
import type { TgpuFn } from 'typegpu'

export const ComputeInput = /* @__PURE__ */ d.struct({
  id: d.vec3u,
  count: d.vec3u,
  time: d.f32,
  dt: d.f32,
  params: d.vec4f,
})

type ComputeOptions<S extends d.AnyWgslStruct = d.AnyWgslStruct> = {
  kernel: TgpuFn
  reads?: { sceneDepth?: boolean; sceneColor?: boolean }
  workgroup?: readonly [number, number, number]
  buffers?: readonly BufferBinding[]
  textures?: readonly TextureBinding[]
  uniforms?: { schema: S; value: d.InferInput<NoInfer<S>> }
}

/** what a compute asset holds: an app kernel, or an engine pass with its own entry point */
type ComputeAsset =
  | ComputeOptions
  | {
      source: { body: string; externals: Record<string, unknown> }
      buffers: readonly BufferBinding[]
    }

export const computeStore = /* @__PURE__ */ new AssetStore<ComputeAsset>(
  'compute',
  () => 64,
  true,
)

export function compute<S extends d.AnyWgslStruct>(
  options: ComputeOptions<S>,
  asset?: AssetOptions,
) {
  const { kernel, reads, workgroup = [64, 1, 1], buffers, textures, uniforms } = options
  const args = [ComputeInput, ...(uniforms ? [uniforms.schema] : [])]
  if (
    kernel.shell.returnType !== d.Void ||
    args.length !== kernel.shell.argTypes.length ||
    args.some((type, i) => type !== kernel.shell.argTypes[i])
  )
    throw new TypeError(
      'Scene.compute kernel takes Scene.ComputeInput and optional uniforms, and returns nothing',
    )
  if (
    workgroup.length !== 3 ||
    workgroup.some((size) => !Number.isInteger(size) || size < 1) ||
    workgroup[0] * workgroup[1] * workgroup[2] > 256
  )
    throw new RangeError(
      'Scene.compute workgroup needs three sizes with a product up to 256',
    )
  const id = computeStore.register(
    { kernel, reads, workgroup, buffers, textures, uniforms },
    {
      ...asset,
      forEachDependency(visit) {
        if (buffers) for (const binding of buffers) visit(binding.buffer)
        if (textures) for (const binding of textures) visit(binding.texture)
      },
    },
  )
  touchAsset(id)
  return id
}

/** an asset that needs the compute GPU code: a kernel, or a buffer an Instances count reads */
export const firstCompute = () =>
  computeStore.entries().next().value?.[0] ?? countBuffers.values().next().value

export const Compute = renderComponent(
  {
    compute: assetField,
    count: d.vec3f,
    order: d.i32,
    every: d.u32,
    params: d.vec4f,
    stage: enumField('frame', 'opaque'),
    camera: entityField,
  },
  {
    count: [1, 1, 1],
    order: 0,
    every: 1,
    params: [0, 0, 0, 0],
    stage: 'frame',
    camera: 0,
  },
  'Compute',
)
