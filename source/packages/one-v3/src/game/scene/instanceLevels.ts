import tgpu, { type TgpuFn } from 'typegpu'
import { mapLayoutEntries, type materialTextures } from './materialTextures'

type Textures = ReturnType<typeof materialTextures>
type Compiled = {
  pipeline: GPUComputePipeline
  input: GPUBindGroupLayout
  maps?: GPUBindGroupLayout
}

/** sorts the instances of a generated batch into the levels of its mesh, for the camera being drawn */
export class InstanceLevels {
  private readonly compiled = new Map<string, Compiled>()
  private readonly pending = new Set<string>()
  private readonly input: GPUBindGroupLayout

  constructor(private readonly device: GPUDevice) {
    const visibility = GPUShaderStage.COMPUTE
    this.input = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility, buffer: {} },
        { binding: 1, visibility, buffer: { type: 'storage' } },
        { binding: 2, visibility, buffer: { type: 'storage' } },
      ],
    })
  }

  get(place: TgpuFn, textures: Textures, load: (work: Promise<void>) => void) {
    const code = tgpu.resolve({
      names: 'random',
      config: textures?.config,
      externals: { ...textures?.externals, instancePlacement: place },
      template: /* wgsl */ `
struct LevelFrame {
  // the camera, and the share of its view a radius of 1 covers at a distance of 1, as in the culling pass
  measure: vec4f,
  count: u32,
  levels: u32,
  radius: f32,
  unused: u32,
  below: array<vec4u, 2>,
}
struct LevelDraw { indices: u32, instances: atomic<u32>, firstIndex: u32, baseVertex: i32, firstInstance: u32 }
@group(0) @binding(0) var<uniform> frame: LevelFrame;
@group(0) @binding(1) var<storage, read_write> slots: array<u32>;
@group(0) @binding(2) var<storage, read_write> draws: array<LevelDraw>;
${textures?.declarations ?? ''}
@compute @workgroup_size(64) fn pick(@builtin(global_invocation_id) id: vec3u) {
  let instance = id.x + id.y * 4194240u;
  if (instance >= frame.count) { return; }
  let m = instancePlacement(instance);
  let scale = sqrt(max(dot(m[0].xyz, m[0].xyz), max(dot(m[1].xyz, m[1].xyz), dot(m[2].xyz, m[2].xyz))));
  if (scale <= 0.0) { return; }
  let reach = select(distance(m[3].xyz, frame.measure.xyz), -1.0, frame.measure.w < 0.0);
  let size = u32(clamp(frame.radius * scale * frame.measure.w / reach, 0.0, 1.0) * 4095.0);
  var level = 0u;
  while (level + 1u < frame.levels && size < frame.below[level / 4u][level % 4u]) { level += 1u; }
  slots[level * frame.count + atomicAdd(&draws[level].instances, 1u)] = instance;
}
`,
    })
    const ready = this.compiled.get(code)
    if (ready || this.pending.has(code)) return ready
    this.pending.add(code)
    const maps =
      textures &&
      this.device.createBindGroupLayout({
        entries: mapLayoutEntries(
          textures.maps,
          textures.bindings,
          () => GPUShaderStage.COMPUTE,
        ),
      })
    load(
      this.device
        .createComputePipelineAsync({
          layout: this.device.createPipelineLayout({
            bindGroupLayouts: maps ? [this.input, maps] : [this.input],
          }),
          compute: {
            module: this.device.createShaderModule({ code }),
            entryPoint: 'pick',
          },
        })
        .then((pipeline) => {
          this.compiled.set(code, { pipeline, input: this.input, maps })
        })
        .finally(() => this.pending.delete(code)),
    )
    return undefined
  }
}
