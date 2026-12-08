import { lengths, resolution, spans, type createOceanSurface } from './oceanSurface'

type Surface = ReturnType<typeof createOceanSurface>['gpu']

const logResolution = 7
const bands = [
  { span: spans[0], peak: 12.3, low: 0.24, high: 4.6, height: 0.31 },
  { span: spans[1], peak: 1.9, low: 2.8, high: 26, height: 0.042 },
]
const cells = bands.length * resolution * resolution
const gravity = 9.81

function makeSpectrum() {
  const out = new Float32Array(cells * 2)
  let seed = 1829
  const uniform = () =>
    ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) + 0.5) / 4294967296
  for (const [layer, band] of bands.entries()) {
    const spacing = (2 * Math.PI) / band.span
    const peak = Math.sqrt((gravity * 2 * Math.PI) / band.peak)
    const start = layer * resolution * resolution * 2
    let variance = 0
    for (let z = 0; z < resolution; z++) {
      for (let x = 0; x < resolution; x++) {
        if (x === resolution / 2 || z === resolution / 2) continue
        const kx = (x < resolution / 2 ? x : x - resolution) * spacing
        const kz = (z < resolution / 2 ? z : z - resolution) * spacing
        const k = Math.hypot(kx, kz)
        if (k <= band.low || k >= band.high) continue
        const omega = Math.sqrt(gravity * k)
        const relative = omega / peak
        const sigma = relative < 1 ? 0.07 : 0.09
        const peakShape = Math.exp(-0.5 * ((relative - 1) / sigma) ** 2)
        const direction = (kx * 0.88 + kz * 0.475) / k
        const spread = 0.1 + Math.max(0, direction) ** (layer === 0 ? 6 : 3)
        const taper = Math.min(
          1,
          (k - band.low) / (0.24 * band.low),
          (band.high - k) / (0.2 * band.high),
        )
        // convert the directional frequency spectrum to energy per wave-number cell
        const power =
          (Math.exp(-1.25 / relative ** 4) * 3.3 ** peakShape * spread * taper) /
          (omega ** 6 * k)
        const radius = Math.sqrt(-power * Math.log(uniform()))
        const angle = 2 * Math.PI * uniform()
        const i = start + (z * resolution + x) * 2
        out[i] = radius * Math.cos(angle)
        out[i + 1] = radius * Math.sin(angle)
        variance += 2 * radius * radius
      }
    }
    const gain = band.height / Math.sqrt(variance)
    const end = start + resolution * resolution * 2
    for (let i = start; i < end; i++) out[i] *= gain
  }
  return out
}

const compute = /* wgsl */ `
const n = ${resolution}u;
const mask = n - 1u;
const spans = ${lengths};
const tau = 6.28318530718;

struct Wave { heightX: vec4f, z: vec2f }
struct Clock { time: f32, delta: f32 }
@group(0) @binding(0) var<uniform> clock: Clock;
@group(0) @binding(1) var<storage, read> spectrum: array<vec2f>;
@group(0) @binding(2) var<storage, read_write> rows: array<Wave>;
@group(0) @binding(3) var<storage, read_write> spatial: array<vec4f>;
@group(0) @binding(4) var<storage, read> oldFoam: array<f32>;
@group(0) @binding(5) var<storage, read_write> newFoam: array<f32>;
@group(0) @binding(6) var displacement: texture_storage_2d_array<rgba16float, write>;
@group(0) @binding(7) var differential: texture_storage_2d_array<rgba16float, write>;
var<workgroup> signal: array<Wave, ${resolution}>;

fn index(x: u32, z: u32, layer: u32) -> u32 {
  return ((layer * n + (z & mask)) * n + (x & mask));
}

fn complex(a: vec2f, b: vec2f) -> vec2f {
  return vec2f(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

fn butterfly(lane: u32) {
  for (var stride = 1u; stride < n; stride *= 2u) {
    if (lane < n / 2u) {
      let j = lane % stride;
      let i = (lane / stride) * (2u * stride) + j;
      let a = signal[i];
      let b = signal[i + stride];
      let phase = tau * f32(j) / f32(2u * stride);
      let twiddle = vec2f(cos(phase), sin(phase));
      let rotated = vec4f(complex(b.heightX.xy, twiddle), complex(b.heightX.zw, twiddle));
      let z = complex(b.z, twiddle);
      signal[i] = Wave(a.heightX + rotated, a.z + z);
      signal[i + stride] = Wave(a.heightX - rotated, a.z - z);
    }
    workgroupBarrier();
  }
}

@compute @workgroup_size(${resolution})
fn transformRows(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) line: vec3u) {
  let x = lane;
  let z = line.x;
  let layer = line.y;
  let bin = vec2i(i32(x), i32(z));
  let centered = select(bin, bin - i32(n), bin >= vec2i(i32(n / 2u)));
  let k = vec2f(centered) * tau / spans[layer];
  let magnitude = length(k);
  let phase = sqrt(${gravity} * magnitude) * clock.time;
  let evolve = vec2f(cos(phase), -sin(phase));
  let a = spectrum[index(x, z, layer)];
  let b = spectrum[index(n - x, n - z, layer)] * vec2f(1.0, -1.0);
  let height = complex(a, evolve) + complex(b, evolve * vec2f(1.0, -1.0));
  let shifted = vec2f(-height.y, height.x) * select(1.15, 0.85, layer == 1u);
  let direction = k / max(magnitude, 0.0001);
  signal[reverseBits(lane) >> ${32 - logResolution}u] =
    Wave(vec4f(height, shifted * direction.x), shifted * direction.y);
  workgroupBarrier();
  butterfly(lane);
  rows[index(x, z, layer)] = signal[lane];
}

@compute @workgroup_size(${resolution})
fn transformColumns(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) line: vec3u) {
  let x = line.x;
  let z = lane;
  let layer = line.y;
  signal[reverseBits(lane) >> ${32 - logResolution}u] = rows[index(x, z, layer)];
  workgroupBarrier();
  butterfly(lane);
  let wave = signal[lane];
  spatial[index(x, z, layer)] = vec4f(wave.heightX.z, wave.heightX.x, wave.z.x, 0.0);
}

@compute @workgroup_size(8, 8)
fn resolve(@builtin(global_invocation_id) point: vec3u) {
  let x = point.x;
  let z = point.y;
  let layer = point.z;
  let i = index(x, z, layer);
  let scale = f32(n) * 0.5 / spans[layer];
  let dx = (spatial[index(x + 1u, z, layer)].xyz - spatial[index(x - 1u, z, layer)].xyz) * scale;
  let dz = (spatial[index(x, z + 1u, layer)].xyz - spatial[index(x, z - 1u, layer)].xyz) * scale;
  let normal = cross(dz + vec3f(0.0, 0.0, 1.0), dx + vec3f(1.0, 0.0, 0.0));
  let jacobian = normal.y;
  let slope = clamp(normal.xz / max(0.24, jacobian), vec2f(-2.5), vec2f(2.5));
  let wave = spatial[i].xyz;
  let crest = (1.0 - smoothstep(0.27, 0.58, jacobian)) * smoothstep(0.02, 0.38, wave.y);
  let drift = min(clock.delta * f32(n) / spans[layer] * vec2f(0.63, 0.34), vec2f(0.98));
  let trail = mix(
    mix(oldFoam[i], oldFoam[index(x - 1u, z, layer)], drift.x),
    mix(oldFoam[index(x, z - 1u, layer)], oldFoam[index(x - 1u, z - 1u, layer)], drift.x),
    drift.y,
  );
  let foam = max(crest, trail * exp(-clock.delta * 1.18));
  newFoam[i] = foam;
  textureStore(displacement, vec2i(point.xy), i32(layer), vec4f(wave, foam));
  textureStore(differential, vec2i(point.xy), i32(layer), vec4f(slope, jacobian, dot(slope, slope)));
}
`

export class OceanWaves {
  static async create(device: GPUDevice, surface: Surface) {
    const module = device.createShaderModule({
      code: compute,
      label: 'ocean spectrum and inverse FFT',
    })
    const pipeline = (entryPoint: string) =>
      device.createComputePipelineAsync({
        label: entryPoint,
        layout: 'auto',
        compute: { module, entryPoint },
      })
    const [rows, columns, resolve] = await Promise.all([
      pipeline('transformRows'),
      pipeline('transformColumns'),
      pipeline('resolve'),
    ])
    return new OceanWaves(device, rows, columns, resolve, surface)
  }

  private readonly buffers: GPUBuffer[]
  private readonly clockBuffer: GPUBuffer
  private readonly groups: GPUBindGroup[]

  private constructor(
    device: GPUDevice,
    private readonly rows: GPUComputePipeline,
    private readonly columns: GPUComputePipeline,
    private readonly resolve: GPUComputePipeline,
    { displacement, differential }: Surface,
  ) {
    const clock = device.createBuffer({
      size: 16,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    })
    const storage = (size: number) =>
      device.createBuffer({
        size,
        usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
      })
    const spectrum = storage(cells * 8)
    device.queue.writeBuffer(spectrum, 0, makeSpectrum())
    const horizontal = storage(cells * 32)
    const spatial = storage(cells * 16)
    const foam = [storage(cells * 4), storage(cells * 4)]
    this.buffers = [clock, spectrum, horizontal, spatial, ...foam]
    this.clockBuffer = clock

    const group = (pipeline: GPUComputePipeline, entries: GPUBindGroupEntry[]) =>
      device.createBindGroup({ layout: pipeline.getBindGroupLayout(0), entries })
    const binding = (binding: number, buffer: GPUBuffer) => ({
      binding,
      resource: { buffer },
    })
    this.groups = [
      group(rows, [binding(0, clock), binding(1, spectrum), binding(2, horizontal)]),
      group(columns, [binding(2, horizontal), binding(3, spatial)]),
      ...foam.map((history, i) =>
        group(resolve, [
          binding(0, clock),
          binding(3, spatial),
          binding(4, history),
          binding(5, foam[1 - i]),
          { binding: 6, resource: displacement },
          { binding: 7, resource: differential },
        ]),
      ),
    ]
  }

  nativeResources() {
    return {
      clock: this.clockBuffer,
      bindings: this.groups,
      passes: [
        { pipeline: this.rows, groups: [resolution, bands.length, 1] },
        { pipeline: this.columns, groups: [resolution, bands.length, 1] },
        {
          pipeline: this.resolve,
          groups: [resolution / 8, resolution / 8, bands.length],
        },
      ],
    }
  }

  dispose() {
    for (const buffer of this.buffers) buffer.destroy()
  }
}
