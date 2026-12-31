import tgpu from 'typegpu'
import { EffectInput } from './effectInput'
import { effectStore } from './effects'
import {
  bufferMaps,
  mapLayoutEntries,
  readOnly,
  textureShader,
  type MaterialMap,
} from './materialTextures'
import { opaqueFogWGSL } from './opaqueFog'
import { cachedPostPipeline, maxHdr, type PostStack } from './post'
import { unrollLoops } from './unrollLoops'
import type { motionGpu } from './motionGpu'
import type { SceneLights } from './sceneLights'
import type { temporalGpu } from './temporalGpu'
import type { TextureUploads } from './textureGpu'

const displayPasses = /* wgsl */ `
@fragment fn gradeDisplay(in: Screen) -> @location(0) vec4f {
  let sample = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  let alpha = clamp(sample.a, 0.0, 1.0);
  let strength = coverage(sample.rgb, alpha);
  if (strength <= 0.0) { return vec4f(0.0); }
  return vec4f(displayColor(sample.rgb, in.uv, strength) * strength, alpha);
}

@fragment fn presentDisplay(in: Screen) -> @location(0) vec4f {
  let color = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  return vec4f(finishDisplay(color.rgb, in.uv, in.position.xy), color.a);
}
`

type Descriptor = NonNullable<ReturnType<typeof effectStore.get>>

const effectShaderInput = (msaa: boolean, opaque = false) => /* wgsl */ `
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_${msaa ? 'multisampled_' : ''}2d;

fn scene_pixelAt(uv: vec2f) -> vec2i {
  let low = vec2i(frame.region.xy);
  return clamp(vec2i(frame.region.xy + uv * frame.region.zw), low, low + vec2i(frame.region.zw) - 1);
}
fn scene_depthAt(at: vec2i) -> f32 { return textureLoad(depth, at, 0); }
struct EffectFrame {
  params: vec4f, region: vec4f, timeWeight: vec4f,
  eye: vec4f, right: vec4f, up: vec4f, forward: vec4f,
  ${opaque ? 'inverseViewProjection: mat4x4f, fogColorNear: vec4f, fog: vec4f,' : ''}
}
@group(0) @binding(2) var<uniform> frame: EffectFrame;
${
  opaque
    ? /* wgsl */ `
${opaqueFogWGSL}
fn scene_mistOver(at: vec2i) -> f32 {
  return scene_mistAt(at, textureLoad(depth, at, 0), frame.region, frame.inverseViewProjection, frame.eye.xyz,
    frame.fogColorNear, frame.fog, frame.timeWeight.x);
}
fn scene_sourceAt(at: vec2i) -> vec4f {
  return scene_withoutFog(textureLoad(source, at, 0), frame.fogColorNear.rgb, scene_mistOver(at));
}`
    : 'fn scene_sourceAt(at: vec2i) -> vec4f { return textureLoad(source, at, 0); }'
}

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
`

type CompiledEffect = {
  pipeline: GPURenderPipeline
  layout: GPUBindGroupLayout | undefined
  lights: boolean
  maps: MaterialMap[]
}

export class EffectGpu {
  private readonly compiled = new Map<number, CompiledEffect>()
  private readonly pending = new Map<number, Promise<void>>()
  readonly postPipelines: {
    input: GPUBindGroupLayout
    grade: GPURenderPipeline
    canvas: GPURenderPipeline
    ldr: GPURenderPipeline
    depthOfField?: GPURenderPipeline
    motion?: Awaited<ReturnType<typeof motionGpu>>
    temporal?: Awaited<ReturnType<typeof temporalGpu>>
  }

  static async create(
    device: GPUDevice,
    post: PostStack,
    format: GPUTextureFormat,
    msaa: boolean,
    lights: SceneLights,
  ) {
    const input = device.createBindGroupLayout({
      entries: [
        {
          binding: 0,
          visibility: GPUShaderStage.FRAGMENT,
          texture: { sampleType: 'float' },
        },
        {
          binding: 1,
          visibility: GPUShaderStage.FRAGMENT,
          texture: { sampleType: 'depth', multisampled: msaa },
        },
        {
          binding: 2,
          visibility: GPUShaderStage.FRAGMENT,
          // no size here: an engine older than this one gives fewer bytes, and an effect
          // that reads only those must still draw.
          buffer: { type: 'uniform', hasDynamicOffset: true },
        },
      ],
    })
    const sceneFormat = post.sceneFormat
    const [canvas, grade, ldr] = await Promise.all([
      post.createPipelineAsync(format, 'presentDisplay', displayPasses, true),
      post.createPipelineAsync(sceneFormat, 'gradeDisplay', displayPasses),
      format === 'rgba8unorm'
        ? undefined
        : post.createPipelineAsync('rgba8unorm', 'presentDisplay', displayPasses, true),
    ])
    return new EffectGpu(device, msaa, sceneFormat, lights, {
      input,
      grade,
      canvas,
      ldr: ldr ?? canvas,
    })
  }

  private constructor(
    private readonly device: GPUDevice,
    private readonly msaa: boolean,
    private readonly sceneFormat: GPUTextureFormat,
    private readonly sceneLights: SceneLights,
    postPipelines: EffectGpu['postPipelines'],
  ) {
    this.postPipelines = postPipelines
  }

  prepare(ids: Iterable<number>) {
    return Promise.all(
      Array.from(ids, (id) => {
        const item = effectStore.resolve(id)
        if (!item || this.compiled.has(item.id)) return
        return this.compileAsync(item.id, item.value)
      }),
    )
  }

  needsTextures(ids: Iterable<number>) {
    for (const id of ids) {
      const value = effectStore.resolve(id)?.value
      if (value?.textures?.length || value?.buffers?.length) return true
    }
    return false
  }

  assets(
    ids: ReadonlySet<number>,
    uploads: TextureUploads | undefined,
    requestTarget: (id: number) => void,
    load: (work: Promise<unknown>, id: number) => void,
  ) {
    const list = []
    for (const id of ids) {
      const item = effectStore.resolve(id)
      if (!item) continue
      const gpu = this.compiled.get(item.id)
      if (!gpu) {
        if (!this.pending.has(item.id)) load(this.compileAsync(item.id, item.value), id)
        continue
      }
      const { pipeline, layout, lights, maps } = gpu
      if (maps.length && !uploads) continue
      const bound = uploads && maps.map((map) => uploads.bind(map, requestTarget))
      if (bound?.includes(undefined)) continue
      list.push({
        id,
        pipeline,
        layout,
        lights,
        display: item.value.stage === 'display',
        opaque: item.value.stage === 'opaque',
        depth: item.value.stage === 'opaque' || Boolean(item.value.reads?.sceneDepth),
        maps: bound ?? [],
      })
    }
    return list
  }

  evict(id: number) {
    this.compiled.delete(id)
    this.pending.delete(id)
  }

  async loadDepthOfField() {
    const { depthOfFieldWGSL } = await import('./depthOfFieldGpu')
    this.postPipelines.depthOfField = await this.postPipeline(
      'depthOfField',
      depthOfFieldWGSL,
    )
  }

  postPipeline(
    entryPoint: string,
    code: string,
    groups: readonly GPUBindGroupLayout[] = [],
    formats?: readonly GPUTextureFormat[],
  ) {
    return this.pipeline(
      entryPoint,
      unrollLoops(effectShaderInput(this.msaa) + code),
      groups,
      this.device,
      formats,
    )
  }

  private pipeline(
    entryPoint: string,
    code: string,
    groups: readonly GPUBindGroupLayout[],
    owner: object,
    formats: readonly GPUTextureFormat[] = [this.sceneFormat],
  ) {
    const key = `${this.sceneFormat}/${entryPoint}/${code}`
    return cachedPostPipeline(
      this.device,
      key,
      () => {
        const module = this.device.createShaderModule({ code })
        return {
          layout: this.device.createPipelineLayout({
            bindGroupLayouts: [this.postPipelines.input, ...groups],
          }),
          vertex: { module, entryPoint: 'fullscreen' },
          fragment: {
            module,
            entryPoint,
            targets: formats.map((format) => ({ format })),
          },
        }
      },
      owner,
    )
  }

  private compileAsync(id: number, descriptor: Descriptor) {
    const existing = this.pending.get(id)
    if (existing) return existing
    const { fragment, uniforms, textures, buffers, reads, stage } = descriptor
    const opaque = stage === 'opaque'
    const maps = [
      ...(textures ?? []).map(({ slot, texture }): MaterialMap => ({
        id: texture,
        kind: slot.kind,
        srgb: false,
        slot,
      })),
      ...bufferMaps(buffers, 'Scene.effect'),
    ]
    readOnly(maps, 'Scene.effect')
    const { config, declarations, externals, bindings } = textureShader(maps, 0)
    const values =
      uniforms && tgpu.const(uniforms.schema, uniforms.schema(uniforms.value))
    const entries = mapLayoutEntries(maps, bindings, () => GPUShaderStage.FRAGMENT)
    const layout = entries.length
      ? this.device.createBindGroupLayout({ entries })
      : undefined
    const { lights, code } = this.sceneLights.withLights(
      tgpu.resolve({
        names: 'random',
        config,
        externals: {
          ...externals,
          EffectInput,
          userEffect: fragment,
          ...(values && { effectValues: values }),
        },
        template: /* wgsl */ `
${effectShaderInput(this.msaa, opaque)}
${declarations}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let drawn = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return drawn; }
  let color = scene_sourceAt(vec2i(pos.xy));
  let z = ${reads?.sceneDepth ? 'textureLoad(depth, vec2i(pos.xy), 0)' : '1.0'};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, 1.0 / frame.region.zw, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${values ? ', effectValues' : ''});
  ${
    opaque
      ? `// only what the effect changed is fogged again, so one that changes nothing leaves the pixel exact
  let changed = (result - color) * frame.timeWeight.y * vec4f(vec3f(1.0 - scene_mistOver(vec2i(pos.xy))), 1.0);
  return clamp(drawn + changed, vec4f(0.0), vec4f(${maxHdr}.0));`
      : stage === 'hdr'
        ? `return min(mix(color, result, frame.timeWeight.y), vec4f(${maxHdr}.0));`
        : 'return mix(color, result, frame.timeWeight.y);'
  }
}
`,
      }),
    )
    const groups = this.sceneLights.groupsWithLights(this.device, layout, lights)
    const work = this.pipeline('run', unrollLoops(code), groups, descriptor)
      .then((pipeline) => {
        if (this.pending.get(id) === work) {
          this.pending.delete(id)
          this.compiled.set(id, { pipeline, layout, lights, maps })
        }
      })
      .catch((error) => {
        if (this.pending.get(id) === work) this.pending.delete(id)
        throw error
      })
    this.pending.set(id, work)
    return work
  }
}
