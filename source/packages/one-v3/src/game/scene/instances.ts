import * as d from 'typegpu/data'
import { InstanceBatch, materialStore, standard } from './components'
import type { TgpuFn } from 'typegpu'

const variants = /* @__PURE__ */ new WeakMap<TgpuFn, Map<number, number>>()

export const Instances = /* @__PURE__ */ Object.assign(
  function Instances({
    mesh,
    material,
    count,
    place,
  }: {
    mesh: number
    material: number
    count: number
    place: TgpuFn
  }) {
    if (!Number.isInteger(count) || count < 0 || count > 0xffffffff)
      throw new RangeError('Scene.Instances count must be a nonnegative u32')
    if (
      place.shell.argTypes.length !== 1 ||
      place.shell.argTypes[0] !== d.u32 ||
      place.shell.returnType !== d.mat4x4f
    )
      throw new TypeError('Scene.Instances place must take a u32 and return a mat4x4f')
    const source = material || standard
    const entry = materialStore.resolve(source)
    if (!entry) throw new RangeError('Scene.Instances requires a material asset')
    let byMaterial = variants.get(place)
    if (!byMaterial) variants.set(place, (byMaterial = new Map()))
    let variant = byMaterial.get(source)
    if (!variant || !materialStore.get(variant)) {
      variant = materialStore.register(
        { ...entry.value, instances: { source, place } },
        {
          dependencies: () => [source],
        },
      )
      byMaterial.set(source, variant)
    }
    return InstanceBatch({ mesh, material: variant, count })
  },
  { kind: InstanceBatch.kind, id: InstanceBatch.id, fields: InstanceBatch.fields },
)
