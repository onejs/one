import tgpu from 'typegpu'
import { recordOf } from '../assets'
import { EffectInput } from './effectInput'
import { effectStore } from './effects'
import { textureShader, type MaterialMap } from './materialTextures'
import { unrollLoops } from './unrollLoops'
import type { motionGpu } from './motionGpu'
import type { PostStack } from './post'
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

const effectShaderInput = (msaa: boolean) => /* wgsl */ `
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_${msaa ? 'multisampled_' : ''}2d;
struct EffectFrame {
  params: vec4f, region: vec4f, timeWeight: vec4f,
  eye: vec4f, right: vec4f, up: vec4f, forward: vec4f,
}
@group(0) @binding(2) var<uniform> frame: EffectFrame;

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
`

type CompiledEffect = {
  pipeline: GPURenderPipeline
  layout: GPUBindGroupLayout | undefined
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
  }

  static async create(
    device: GPUDevice,
    post: PostStack,
    format: GPUTextureFormat,
    msaa: boolean,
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
          buffer: { type: 'uniform', hasDynamicOffset: true, minBindingSize: 112 },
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
    return new EffectGpu(device, msaa, sceneFormat, {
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
    for (const id of ids) if (effectStore.resolve(id)?.value.textures?.length) return true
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
      const { pipeline, layout, maps } = gpu
      if (maps.length && !uploads) continue
      list.push({
        id,
        pipeline,
        layout,
        display: item.value.stage === 'display',
        depth: Boolean(item.value.reads?.sceneDepth),
        maps: uploads
          ? maps.map((map) => {
              const target = recordOf(map.id)?.kind === 'renderTarget' ? map.id : 0
              if (target) requestTarget(target)
              return { ...uploads.get(map, Boolean(target)), target }
            })
          : [],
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

  postPipeline(entryPoint: string, code: string, extra?: GPUBindGroupLayout) {
    const module = this.device.createShaderModule({
      code: effectShaderInput(this.msaa) + code,
    })
    return this.device.createRenderPipelineAsync({
      layout: this.device.createPipelineLayout({
        bindGroupLayouts: extra
          ? [this.postPipelines.input, extra]
          : [this.postPipelines.input],
      }),
      vertex: { module, entryPoint: 'fullscreen' },
      fragment: { module, entryPoint, targets: [{ format: this.sceneFormat }] },
    })
  }

  private compileAsync(id: number, descriptor: Descriptor) {
    const existing = this.pending.get(id)
    if (existing) return existing
    const { fragment, uniforms, textures, reads } = descriptor
    const maps = (textures ?? []).map(
      ({ slot, texture }): MaterialMap => ({
        id: texture,
        kind: slot.kind,
        srgb: false,
        slot,
      }),
    )
    const { config, declarations } = textureShader(maps, 0)
    const values =
      uniforms && tgpu.const(uniforms.schema, uniforms.schema(uniforms.value))
    const entries: GPUBindGroupLayoutEntry[] = []
    for (const [index, { kind }] of maps.entries()) {
      entries.push(
        {
          binding: index * 2,
          visibility: GPUShaderStage.FRAGMENT,
          texture: { viewDimension: kind },
        },
        {
          binding: index * 2 + 1,
          visibility: GPUShaderStage.FRAGMENT,
          sampler: { type: 'filtering' },
        },
      )
    }
    const layout = entries.length
      ? this.device.createBindGroupLayout({ entries })
      : undefined
    const module = this.device.createShaderModule({
      code: unrollLoops(
        tgpu.resolve({
          config,
          externals: {
            EffectInput,
            userEffect: fragment,
            ...(values && { effectValues: values }),
          },
          template: /* wgsl */ `
${effectShaderInput(this.msaa)}
${declarations}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let color = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return color; }
  let z = ${reads?.sceneDepth ? 'textureLoad(depth, vec2i(pos.xy), 0)' : '1.0'};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, 1.0 / frame.region.zw, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${values ? ', effectValues' : ''});
  return mix(color, result, frame.timeWeight.y);
}
`,
        }),
      ),
    })
    const bindGroupLayouts = [this.postPipelines.input]
    if (layout) bindGroupLayouts.push(layout)
    const work = this.device
      .createRenderPipelineAsync({
        layout: this.device.createPipelineLayout({ bindGroupLayouts }),
        vertex: { module, entryPoint: 'fullscreen' },
        fragment: { module, entryPoint: 'run', targets: [{ format: this.sceneFormat }] },
      })
      .then((pipeline) => {
        if (this.pending.get(id) === work) {
          this.pending.delete(id)
          this.compiled.set(id, { pipeline, layout, maps })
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
