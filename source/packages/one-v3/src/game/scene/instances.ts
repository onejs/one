import * as d from 'typegpu/data'
import { ownAssets } from '../assets'
import { bufferStore } from './buffers'
import { InstanceBatch, materialStore, meshLods, standard } from './components'
import type { TgpuFn } from 'typegpu'

const variants = /* @__PURE__ */ new WeakMap<TgpuFn, Map<string, number>>()

export const Instances = /* @__PURE__ */ Object.assign(
  function Instances({
    mesh,
    material,
    count,
    place,
  }: {
    mesh: number
    material: number
    count: number | { buffer: number; offset?: number }
    place: TgpuFn
  }) {
    if (typeof count === 'object') {
      const { buffer, offset = 0 } = count
      const bytes = bufferStore.get(buffer)?.bytes
      if (!bytes || !Number.isInteger(offset) || offset < 0 || offset * 4 + 4 > bytes)
        throw new RangeError('Scene.Instances count needs a u32 inside a buffer asset')
    } else if (!Number.isInteger(count) || count < 0 || count > 0xffffffff)
      throw new RangeError('Scene.Instances count must be a nonnegative u32')
    const source = material || standard
    const entry = materialStore.resolve(source)
    if (!entry) throw new RangeError('Scene.Instances requires a material asset')
    let byMaterial = variants.get(place)
    if (!byMaterial) variants.set(place, (byMaterial = new Map()))
    const { alpha, transmission, liquid } = entry.value
    // blended instances keep their order, and a count on the GPU leaves the lists no size
    const levels =
      typeof count === 'number' &&
      Boolean(meshLods(mesh)) &&
      (alpha === 'opaque' || alpha === 'mask') &&
      !transmission &&
      !liquid
    const key = `${source}/${levels}`
    let variant = byMaterial.get(key)
    if (!variant || !materialStore.get(variant)) {
      variant = materialStore.register(
        { ...entry.value, instances: { source, place, levels } },
        {
          forEachDependency: (visit) => visit(source),
          onDrop: () => byMaterial.delete(key),
        },
      )
      ownAssets(entry.record, variant)
      byMaterial.set(key, variant)
    }
    // a batch needs a nonzero count to exist; the GPU value replaces it at draw time
    return InstanceBatch(
      typeof count === 'object'
        ? {
            mesh,
            material: variant,
            count: 1,
            countBuffer: count.buffer,
            countOffset: count.offset ?? 0,
          }
        : { mesh, material: variant, count },
    )
  },
  { kind: InstanceBatch.kind, id: InstanceBatch.id, fields: InstanceBatch.fields },
)
