import * as d from 'typegpu/data'
import { AssetStore, type AssetOptions } from '../assets'
import { assetField, entityField, renderComponent } from '../world'
import { EffectInput } from './effectInput'
import type { BufferBinding } from './buffers'
import type { TextureBinding } from './texture'
import type { TgpuFn } from 'typegpu'

type EffectOptions<S extends d.AnyWgslStruct = d.AnyWgslStruct> = {
  stage: 'opaque' | 'hdr' | 'display'
  reads?: { sceneDepth?: boolean }
  uniforms?: { schema: S; value: d.InferInput<NoInfer<S>> }
  textures?: readonly TextureBinding[]
  buffers?: readonly BufferBinding[]
  fragment: TgpuFn
}

export const effectStore = /* @__PURE__ */ new AssetStore<EffectOptions>(
  'effect',
  () => 64,
  true,
)

export function effect<S extends d.AnyWgslStruct>(
  options: EffectOptions<S>,
  asset?: AssetOptions,
) {
  const { stage, reads, uniforms, textures, buffers, fragment } = options
  const args = [EffectInput, ...(uniforms ? [uniforms.schema] : [])]
  if (
    fragment.shell.returnType !== d.vec4f ||
    args.length !== fragment.shell.argTypes.length ||
    args.some((type, i) => type !== fragment.shell.argTypes[i])
  )
    throw new TypeError(
      'Scene.effect fragment takes Scene.EffectInput and optional uniforms, and returns vec4f',
    )
  if (textures && new Set(textures.map(({ slot }) => slot)).size !== textures.length)
    throw new TypeError('Scene.effect repeats a texture slot')
  return effectStore.register(
    { stage, reads, uniforms, textures, buffers, fragment },
    {
      ...asset,
      forEachDependency(visit) {
        if (textures) for (const binding of textures) visit(binding.texture)
        if (buffers) for (const binding of buffers) visit(binding.buffer)
      },
    },
  )
}

export const Effect = renderComponent(
  {
    effect: assetField,
    camera: entityField,
    order: d.i32,
    weight: d.f32,
    params: d.vec4f,
  },
  { camera: 0, order: 0, weight: 1, params: [0, 0, 0, 0] },
  'Effect',
)
