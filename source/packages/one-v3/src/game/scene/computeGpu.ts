import tgpu from 'typegpu'
import { recordOf } from '../assets'
import { gpuBuffer } from './bufferGpu'
import { ViewCamera } from './cameraInput'
import { Compute, ComputeInput, computeStore } from './compute'
import {
  bufferMaps,
  mapLayoutEntries,
  textureMaps,
  textureShader,
  type MaterialMap,
} from './materialTextures'
import { opaqueFogWGSL } from './opaqueFog'
import { unrollLoops } from './unrollLoops'
import type { World } from '../world'
import type { SceneLights } from './sceneLights'
import type { TextureUploads } from './textureGpu'

const cameraShader = (msaa: boolean, depth: boolean, color: boolean) => /* wgsl */ `
struct scene_CameraFrame { view: ViewCamera, origin: vec4f, fogColorNear: vec4f, fog: vec4f }
@group(0) @binding(1) var<uniform> scene_camera: scene_CameraFrame;

fn scene_pixel(pixel: vec2u) -> vec2i {
  let camera = scene_camera;
  return vec2i(camera.origin.xy) + vec2i(min(pixel, vec2u(camera.view.size) - 1u));
}
${
  depth
    ? `@group(0) @binding(2) var scene_depth: texture_depth_${msaa ? 'multisampled_' : ''}2d;`
    : ''
}
${
  color
    ? /* wgsl */ `
@group(0) @binding(3) var scene_color: texture_2d<f32>;
${opaqueFogWGSL}
fn scene_opaqueLight(at: vec2i) -> vec4f {
  let camera = scene_camera;
  let mist = scene_mistAt(at, textureLoad(scene_depth, at, 0), vec4f(camera.origin.xy, camera.view.size),
    camera.view.inverseViewProjection, camera.view.eye, camera.fogColorNear, camera.fog, frame.timeDt.x);
  return scene_withoutFog(textureLoad(scene_color, at, 0), camera.fogColorNear.rgb, mist);
}`
    : ''
}
`

type Descriptor = NonNullable<ReturnType<typeof computeStore.get>>

/** the parts of a camera a kernel binds, which Frame Core matches in the same order */
type CameraReads = { camera: boolean; depth: boolean; color: boolean; lights: boolean }

type Compiled = {
  pipeline: GPUComputePipeline
  layout: GPUBindGroupLayout | undefined
  reads: CameraReads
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
    {
      layout: GPUBindGroupLayout | undefined
      reads: CameraReads
      pipeline: Promise<GPUComputePipeline>
    }
  >()

  constructor(
    private readonly device: GPUDevice,
    private readonly msaa: boolean,
    private readonly world: World,
    private readonly lights: SceneLights,
  ) {}

  private frameLayout({ camera, depth, color }: CameraReads) {
    const visibility = GPUShaderStage.COMPUTE
    const entries: GPUBindGroupLayoutEntry[] = [{ binding: 0, visibility, buffer: {} }]
    if (camera) entries.push({ binding: 1, visibility, buffer: {} })
    if (depth)
      entries.push({
        binding: 2,
        visibility,
        texture: { sampleType: 'depth', multisampled: this.msaa },
      })
    if (color) entries.push({ binding: 3, visibility, texture: {} })
    return this.device.createBindGroupLayout({ entries })
  }

  /** compute assets that sample or write textures need the texture tools first */
  needsTextures(ids: Iterable<number>) {
    for (const id of ids) {
      const value = computeStore.get(id)
      if (value && 'kernel' in value && value.textures?.length) return true
    }
    return false
  }

  assets(
    computeIds: ReadonlySet<number>,
    countBufferIds: ReadonlySet<number>,
    uploads: TextureUploads | undefined,
    target: (id: number) => GPUTextureView | undefined,
    load: (work: Promise<unknown>, id: number) => void,
  ) {
    const list: (Partial<CameraReads> & {
      id: number
      pipeline?: GPUComputePipeline
      workgroup?: number[]
      bindings?: GPUBindGroup
      buffer?: GPUBuffer
    })[] = []
    for (const id of countBufferIds) {
      const buffer = gpuBuffer(this.device, id)
      if (buffer) list.push({ id, buffer })
    }
    for (const id of computeIds) {
      const value = computeStore.get(id)
      if (!value) continue
      const gpu = this.compiled.get(id)
      if (!gpu) {
        if (!this.pending.has(id)) load(this.compile(id, value), id)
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
          const asset = recordOf(map.id)
          const drawn = asset?.kind === 'renderTarget'
          if (drawn && !target(map.id)) break
          const { view: own, sampler } = uploads.get(map, drawn)
          // resolving starts the load, but a kernel must never write to a shared placeholder
          if (map.slot?.access === 'write' && asset?.state !== 'ready') break
          const view = target(map.id) ?? own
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
      const [x, y, z] = ('kernel' in value && value.workgroup) || [64, 1, 1]
      list.push({
        id,
        pipeline: gpu.pipeline,
        workgroup: [x, y, z],
        bindings: gpu.group,
        ...gpu.reads,
      })
    }
    return list
  }

  evict(id: number) {
    this.compiled.delete(id)
    this.pending.delete(id)
  }

  // async so a kernel the checks below refuse reaches the scene's onError
  private async compile(id: number, descriptor: Descriptor) {
    const app = 'kernel' in descriptor ? descriptor : undefined
    const source = 'source' in descriptor ? descriptor.source : undefined
    const maps = [
      ...bufferMaps(descriptor.buffers, 'Scene.compute'),
      ...textureMaps(app?.textures, 'Scene.compute'),
    ]
    const { config, declarations, externals, bindings } = textureShader(maps, 0)
    const color = Boolean(app?.reads?.sceneColor)
    const depth = color || Boolean(app?.reads?.sceneDepth)
    const values =
      app?.uniforms &&
      tgpu.const(app.uniforms.schema, app.uniforms.schema(app.uniforms.value))
    const { lights, code: shader } = this.lights.withLights(
      tgpu.resolve({
        names: 'random',
        config,
        externals: {
          ...externals,
          ...(app
            ? { ComputeInput, ViewCamera, userCompute: app.kernel }
            : source?.externals),
          ...(values && { computeValues: values }),
        },
        template: /* wgsl */ `
// count.w is the entity; position, rotation and scale are its own pose
struct ComputeFrame {
  count: vec4u, timeDt: vec4f, params: vec4f,
  position: vec4f, rotation: vec4f, scale: vec4f,
}
@group(0) @binding(0) var<uniform> frame: ComputeFrame;
${app ? cameraShader(this.msaa, depth, color) : ''}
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
    const code = unrollLoops(shader)
    for (const [read, load] of [
      ['sceneDepth', 'loadSceneDepth'],
      ['sceneColor', 'loadSceneColor'],
    ] as const)
      if (code.includes(load) && !app?.reads?.[read])
        throw new Error(`Scene.${load} needs reads: { ${read}: true } on Scene.compute`)
    // Scene.viewCamera is the only thing that spells this out
    const camera = depth || lights || code.includes('scene_camera.view')
    if (camera)
      for (const row of this.world.query(Compute)) {
        const use = row.get(Compute)
        if (use.compute === id && use.stage === 'frame')
          throw new Error(
            "a kernel that reads its camera needs Scene.Compute stage: 'opaque'",
          )
      }
    let shared = this.shared.get(code)
    if (!shared) {
      const reads = { camera, depth, color, lights }
      const entries = mapLayoutEntries(maps, bindings, () => GPUShaderStage.COMPUTE)
      const layout = entries.length
        ? this.device.createBindGroupLayout({ entries })
        : undefined
      const frame = this.frameLayout(reads)
      shared = {
        layout,
        reads,
        pipeline: this.device.createComputePipelineAsync({
          layout: this.device.createPipelineLayout({
            bindGroupLayouts: [
              frame,
              ...this.lights.groupsWithLights(this.device, layout, lights),
            ],
          }),
          compute: {
            module: this.device.createShaderModule({ code }),
            entryPoint: 'run',
          },
        }),
      }
      this.shared.set(code, shared)
    }
    const { layout, reads } = shared
    const work = shared.pipeline
      .then((pipeline) => {
        if (this.pending.get(id) !== work) return
        this.pending.delete(id)
        this.compiled.set(id, { pipeline, layout, reads, maps, bindings, resources: [] })
      })
      .catch((error) => {
        if (this.pending.get(id) === work) this.pending.delete(id)
        this.shared.delete(code)
        throw error
      })
    this.pending.set(id, work)
    await work
  }
}
