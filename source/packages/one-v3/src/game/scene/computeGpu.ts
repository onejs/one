import tgpu from 'typegpu'
import { gpuBuffer } from './bufferGpu'
import { countBuffers } from './buffers'
import { ComputeInput, computeStore } from './compute'
import {
  bufferMaps,
  mapLayoutEntries,
  textureMaps,
  textureShader,
  type MaterialMap,
} from './materialTextures'
import { unrollLoops } from './unrollLoops'
import type { TextureUploads } from './textureGpu'

type Descriptor = NonNullable<ReturnType<typeof computeStore.get>>

type Compiled = {
  pipeline: GPUComputePipeline
  layout: GPUBindGroupLayout | undefined
  maps: MaterialMap[]
  bindings: readonly number[]
  resources: (GPUBuffer | GPUTextureView)[]
  group?: GPUBindGroup
}

export class ComputeGpu {
  private readonly compiled = new Map<number, Compiled>()
  private readonly pending = new Map<number, Promise<void>>()
  // emitters and repeated kernels share one layout and pipeline per shader
  private readonly shared = new Map<
    string,
    { layout: GPUBindGroupLayout | undefined; pipeline: Promise<GPUComputePipeline> }
  >()
  private readonly frame: GPUBindGroupLayout

  constructor(private readonly device: GPUDevice) {
    this.frame = device.createBindGroupLayout({
      entries: [{ binding: 0, visibility: GPUShaderStage.COMPUTE, buffer: {} }],
    })
  }

  /** compute assets that sample or write textures need the texture tools first */
  needsTextures() {
    return computeStore
      .entries()
      .some(({ value }) => value && 'kernel' in value && value.textures?.length)
  }

  assets(
    uploads: TextureUploads | undefined,
    load: (work: Promise<unknown>, id: number) => void,
  ) {
    const list: {
      id: number
      pipeline?: GPUComputePipeline
      workgroup?: number[]
      bindings?: GPUBindGroup
      buffer?: GPUBuffer
    }[] = []
    for (const id of countBuffers) {
      const buffer = gpuBuffer(this.device, id)
      if (buffer) list.push({ id, buffer })
      else countBuffers.delete(id)
    }
    for (const { id } of computeStore.entries()) {
      const item = computeStore.resolve(id)
      if (!item) continue
      const gpu = this.compiled.get(item.id)
      if (!gpu) {
        if (!this.pending.has(item.id)) load(this.compile(item.id, item.value), id)
        continue
      }
      const resources: Compiled['resources'] = []
      const entries: GPUBindGroupEntry[] = []
      for (const [i, map] of gpu.maps.entries()) {
        const binding = gpu.bindings[i]!
        if (map.kind === 'buffer') {
          const buffer = gpuBuffer(this.device, map.id)
          if (!buffer) break
          resources.push(buffer)
          entries.push({ binding, resource: { buffer } })
        } else {
          if (!uploads) break
          const { view, sampler } = uploads.get(map)
          resources.push(view)
          entries.push({ binding, resource: view })
          if (map.slot?.access !== 'write')
            entries.push({ binding: binding + 1, resource: sampler })
        }
      }
      if (resources.length !== gpu.maps.length) continue
      if (gpu.layout && resources.some((resource, i) => resource !== gpu.resources[i])) {
        gpu.resources = resources
        gpu.group = this.device.createBindGroup({ layout: gpu.layout, entries })
      }
      const [x, y, z] = ('kernel' in item.value && item.value.workgroup) || [64, 1, 1]
      list.push({ id, pipeline: gpu.pipeline, workgroup: [x, y, z], bindings: gpu.group })
    }
    return list
  }

  evict(id: number) {
    this.compiled.delete(id)
    this.pending.delete(id)
  }

  private compile(id: number, descriptor: Descriptor) {
    const app = 'kernel' in descriptor ? descriptor : undefined
    const source = 'source' in descriptor ? descriptor.source : undefined
    const maps = [
      ...bufferMaps(descriptor.buffers, 'Scene.compute'),
      ...textureMaps(app?.textures, 'Scene.compute'),
    ]
    const { config, declarations, externals, bindings } = textureShader(maps, 0)
    const values =
      app?.uniforms &&
      tgpu.const(app.uniforms.schema, app.uniforms.schema(app.uniforms.value))
    const code = unrollLoops(
      tgpu.resolve({
        config,
        externals: {
          ...externals,
          ...(app ? { ComputeInput, userCompute: app.kernel } : source?.externals),
          ...(values && { computeValues: values }),
        },
        template: /* wgsl */ `
// count.w is the entity; position, rotation and scale are its own pose
struct ComputeFrame {
  count: vec4u, timeDt: vec4f, params: vec4f,
  position: vec4f, rotation: vec4f, scale: vec4f,
}
@group(0) @binding(0) var<uniform> frame: ComputeFrame;
${declarations}
${
  app
    ? `
@compute @workgroup_size(${(app.workgroup ?? [64, 1, 1]).join(', ')})
fn run(@builtin(global_invocation_id) id: vec3u) {
  if (any(id >= frame.count.xyz)) { return; }
  userCompute(ComputeInput(id, frame.count.xyz, frame.timeDt.x, frame.timeDt.y, frame.params)${values ? ', computeValues' : ''});
}`
    : source?.body
}
`,
      }),
    )
    let shared = this.shared.get(code)
    if (!shared) {
      const entries = mapLayoutEntries(maps, bindings, () => GPUShaderStage.COMPUTE)
      const layout = entries.length
        ? this.device.createBindGroupLayout({ entries })
        : undefined
      shared = {
        layout,
        pipeline: this.device.createComputePipelineAsync({
          layout: this.device.createPipelineLayout({
            bindGroupLayouts: layout ? [this.frame, layout] : [this.frame],
          }),
          compute: {
            module: this.device.createShaderModule({ code }),
            entryPoint: 'run',
          },
        }),
      }
      this.shared.set(code, shared)
    }
    const { layout } = shared
    const work = shared.pipeline
      .then((pipeline) => {
        if (this.pending.get(id) !== work) return
        this.pending.delete(id)
        this.compiled.set(id, { pipeline, layout, maps, bindings, resources: [] })
      })
      .catch((error) => {
        if (this.pending.get(id) === work) this.pending.delete(id)
        this.shared.delete(code)
        throw error
      })
    this.pending.set(id, work)
    return work
  }
}
