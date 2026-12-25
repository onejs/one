import { recordOf } from '../assets'
import { materialStore } from './components'
import type { SceneLights } from './sceneLights'

/** Frame Core draws the probes' surroundings with this in place of a camera's material */
export const surveyCamera = 0xffffffff

// a probe holds six 16 px faces, an 8 px irradiance tile and a 16 px distance tile, both with
// a 1 px border so the sampler can filter across the octahedral edge
const probesWGSL = /* wgsl */ `
const probeColumns = 16u;
const probeFace = 16u;

struct ProbeVolume {
  centerFirst: vec4f,
  extentBlend: vec4f,
  countsGain: vec4f,
}
struct Probes {
  volumes: array<ProbeVolume, 4>,
  // the first probe to update, how many, and one over the camera's exposure
  update: vec4f,
  // the sun's view over the volumes: right and half its width, up, forward and its depth, eye
  sunRight: vec4f,
  sunUp: vec4f,
  sunForward: vec4f,
  sunEye: vec4f,
}

fn probeOctahedral(n: vec3f) -> vec2f {
  let p = n.xy / (abs(n.x) + abs(n.y) + abs(n.z));
  let folded = (1.0 - abs(p.yx)) * select(vec2f(-1.0), vec2f(1.0), p >= vec2f(0.0));
  return select(folded, p, n.z >= 0.0);
}
fn probeRay(p: vec2f) -> vec3f {
  let z = 1.0 - abs(p.x) - abs(p.y);
  let t = max(-z, 0.0);
  return normalize(vec3f(p + select(vec2f(t), vec2f(-t), p >= vec2f(0.0)), z));
}
fn probeTile(probe: u32) -> vec2u {
  return vec2u(probe % probeColumns, probe / probeColumns);
}
`

/** light bounced onto a point inside a volume of probes, and how much of it the volume decides */
const bouncedLightWGSL = /* wgsl */ `
fn bouncedLight(world: vec3f, n: vec3f) -> vec4f {
  var sum = vec3f(0.0);
  var covered = 0.0;
  for (var v = 0u; v < 4u; v++) {
    let volume = probes.volumes[v];
    let counts = volume.countsGain.xyz;
    if (counts.x <= 0.0) { continue; }
    let extent = volume.extentBlend.xyz;
    let outside = length(max(abs(world - volume.centerFirst.xyz) - extent, vec3f(0.0)));
    let share = (1.0 - smoothstep(0.0, max(0.0001, volume.extentBlend.w), outside)) * (1.0 - covered);
    if (share <= 0.0) { continue; }
    let cell = 2.0 * extent / counts;
    let low = volume.centerFirst.xyz - extent;
    let at = world + n * (0.08 * min(cell.x, min(cell.y, cell.z)));
    let p = clamp((at - low) / cell - 0.5, vec3f(0.0), counts - 1.0);
    let base = min(floor(p), max(counts - 2.0, vec3f(0.0)));
    let f = p - base;
    let tiles = vec2f(textureDimensions(probeIrradiance)) / 8.0;
    var light = vec3f(0.0);
    var weights = 0.0;
    for (var i = 0u; i < 8u; i++) {
      let o = vec3f(f32(i & 1u), f32((i >> 1u) & 1u), f32(i >> 2u));
      let q = min(base + o, counts - 1.0);
      let tile = vec2f(probeTile(u32(volume.centerFirst.w + q.x + counts.x * (q.y + counts.y * q.z))));
      let offset = at - (low + (q + 0.5) * cell);
      let dist = length(offset);
      let along = offset / max(dist, 1e-4);
      let near = mix(1.0 - f, f, o);
      let wrap = (1.0 - dot(along, n)) * 0.5;
      var w = max(near.x * near.y * near.z, 1e-4) * (wrap * wrap + 0.002);
      let reach = textureSampleLevel(probeDistance, probeSampler, (tile + 0.5 + probeOctahedral(along) * 0.4375) / tiles, 0.0).xy;
      if (dist > reach.x) {
        let variance = max(reach.y - reach.x * reach.x, 0.002);
        let past = dist - reach.x;
        let seen = saturate((variance / (variance + past * past) - 0.2) * 1.25);
        w *= max(seen * seen * seen, 1e-6);
      }
      light += textureSampleLevel(probeIrradiance, probeSampler, (tile + 0.5 + probeOctahedral(n) * 0.375) / tiles, 0.0).rgb * w;
      weights += w;
    }
    sum += light / weights * volume.countsGain.w * share;
    covered += share;
  }
  return vec4f(sum, covered);
}
`

/** the same lookup for materials, on the environment's bindings */
export const materialProbesWGSL = /* wgsl */ `
${probesWGSL}
@group(2) @binding(8) var<uniform> probes: Probes;
@group(2) @binding(9) var probeIrradiance: texture_2d<f32>;
@group(2) @binding(10) var probeDistance: texture_2d<f32>;
${bouncedLightWGSL.replaceAll('probeSampler', 'environmentSampler')}
`

const kernelsWGSL = /* wgsl */ `
${probesWGSL}
@group(0) @binding(0) var<uniform> probes: Probes;
@group(0) @binding(1) var probeSurfaces: texture_2d<u32>;
@group(0) @binding(2) var probeIrradiance: texture_2d<f32>;
@group(0) @binding(3) var probeDistance: texture_2d<f32>;
@group(0) @binding(4) var probeSampler: sampler;
@group(0) @binding(5) var<storage, read_write> probeLight: array<vec4f>;
@group(0) @binding(6) var probeSun: texture_depth_2d;
${bouncedLightWGSL}

// one tap is enough: a probe averages hundreds of these. past the sun's view everything is lit
fn sunlit(world: vec3f, n: vec3f) -> bool {
  let texel = 2.0 * probes.sunRight.w / f32(textureDimensions(probeSun).x);
  let offset = world + n * (1.5 * texel) - probes.sunEye.xyz;
  let at = vec2f(dot(offset, probes.sunRight.xyz), -dot(offset, probes.sunUp.xyz)) / probes.sunRight.w * 0.5 + 0.5;
  if (any(at < vec2f(0.0)) || any(at >= vec2f(1.0))) { return true; }
  let near = textureLoad(probeSun, vec2u(at * vec2f(textureDimensions(probeSun))), 0);
  return dot(offset, probes.sunForward.xyz) - texel <= near * probes.sunForward.w;
}

struct Texel { ray: vec3f, solid: f32, at: vec2u }

// the faces as the reflection probe orientations draw them
fn faceTexel(probe: u32, i: u32) -> Texel {
  let face = i / (probeFace * probeFace);
  let xy = vec2u(i % probeFace, (i / probeFace) % probeFace);
  let uv = (vec2f(xy) + 0.5) / f32(probeFace) * 2.0 - 1.0;
  var ray: vec3f;
  switch face {
    case 0u: { ray = vec3f(1.0, -uv.y, uv.x); }
    case 1u: { ray = vec3f(-1.0, -uv.y, -uv.x); }
    case 2u: { ray = vec3f(-uv.x, 1.0, uv.y); }
    case 3u: { ray = vec3f(-uv.x, -1.0, -uv.y); }
    case 4u: { ray = vec3f(-uv.x, -uv.y, 1.0); }
    default: { ray = vec3f(uv.x, -uv.y, -1.0); }
  }
  let tile = probeTile(probe) * vec2u(probeFace * 6u, probeFace);
  return Texel(normalize(ray), pow(1.0 + dot(uv, uv), -1.5), tile + vec2u(face * probeFace, 0u) + xy);
}

fn probeCenter(probe: u32) -> vec3f {
  for (var v = 0u; v < 4u; v++) {
    let volume = probes.volumes[v];
    let n = vec3u(volume.countsGain.xyz);
    let first = u32(volume.centerFirst.w);
    if (probe < first || probe >= first + n.x * n.y * n.z) { continue; }
    let i = probe - first;
    let q = vec3f(f32(i % n.x), f32((i / n.x) % n.y), f32(i / (n.x * n.y)));
    return volume.centerFirst.xyz + (2.0 * (q + 0.5) / volume.countsGain.xyz - 1.0) * volume.extentBlend.xyz;
  }
  return vec3f(0.0);
}

const texels = 6u * probeFace * probeFace;
var<workgroup> parts: array<array<vec3f, 9>, 64>;

@compute @workgroup_size(64) fn relight(
  @builtin(workgroup_id) group: vec3u, @builtin(local_invocation_index) lane: u32) {
  let probe = u32(probes.update.x) + group.x;
  let center = probeCenter(probe);
  var c: array<vec3f, 9>;
  for (var i = lane; i < texels; i += 64u) {
    let texel = faceTexel(probe, i);
    let hit = textureLoad(probeSurfaces, texel.at, 0);
    let dist = f32(hit.z) / 4096.0;
    if (dist <= 0.0) { continue; }
    let d = texel.ray;
    let world = center + d * dist;
    let n = probeRay(unpack2x16snorm(hit.y));
    var lux = bouncedLight(world, n).rgb;
    for (var l = 0u; l < scene_lightCount(); l++) {
      let sample = scene_light(l, world);
      var lit = sample.shadow;
      if (l == 0u && probes.sunEye.w > 0.0) { lit = f32(sunlit(world, n)); }
      lux += sample.color * (lit * max(dot(n, sample.direction), 0.0));
    }
    let glow = unpack4x8unorm(hit.w);
    let light = (unpack4x8unorm(hit.x).rgb * lux / 3.14159265
      + glow.rgb * (exp2(glow.a * 16.0) - 1.0) * probes.update.z) * texel.solid;
    c[0] += light * 0.282095;
    c[1] += light * 0.488603 * d.y;
    c[2] += light * 0.488603 * d.z;
    c[3] += light * 0.488603 * d.x;
    c[4] += light * 1.092548 * d.x * d.y;
    c[5] += light * 1.092548 * d.y * d.z;
    c[6] += light * 0.315392 * (3.0 * d.z * d.z - 1.0);
    c[7] += light * 1.092548 * d.x * d.z;
    c[8] += light * 0.546274 * (d.x * d.x - d.y * d.y);
  }
  parts[lane] = c;
  workgroupBarrier();
  if (lane >= 9u) { return; }
  var sum = vec3f(0.0);
  for (var i = 0u; i < 64u; i++) { sum += parts[i][lane]; }
  // each texel covers 4 / face^2 of a unit cube face
  probeLight[probe * 9u + lane] = vec4f(sum * 4.0 / f32(probeFace * probeFace), 0.0);
}
`

const resolveWGSL = /* wgsl */ `
@group(1) @binding(0) var resolved: texture_storage_2d<rgba16float, write>;

fn tileRay(at: vec2u, size: u32) -> vec3f {
  // the border repeats the texel the octahedral map folds onto
  var p = (vec2f(at) + 0.5 - f32(size) * 0.5) / (f32(size) * 0.5 - 1.0);
  if (abs(p.x) > 1.0) { p = vec2f(sign(p.x) * 2.0 - p.x, -p.y); }
  if (abs(p.y) > 1.0) { p = vec2f(-p.x, sign(p.y) * 2.0 - p.y); }
  return probeRay(p);
}

@compute @workgroup_size(8, 8) fn resolveLight(
  @builtin(workgroup_id) group: vec3u, @builtin(local_invocation_id) at: vec3u) {
  let probe = u32(probes.update.x) + group.x;
  let n = tileRay(at.xy, 8u);
  let s = probe * 9u;
  let lux = 3.141593 * 0.282095 * probeLight[s].rgb
    + 2.094395 * 0.488603 * (n.y * probeLight[s + 1u].rgb + n.z * probeLight[s + 2u].rgb + n.x * probeLight[s + 3u].rgb)
    + 0.785398 * (1.092548 * (n.x * n.y * probeLight[s + 4u].rgb + n.y * n.z * probeLight[s + 5u].rgb + n.x * n.z * probeLight[s + 7u].rgb)
      + 0.315392 * (3.0 * n.z * n.z - 1.0) * probeLight[s + 6u].rgb + 0.546274 * (n.x * n.x - n.y * n.y) * probeLight[s + 8u].rgb);
  textureStore(resolved, probeTile(probe) * 8u + at.xy, vec4f(max(lux, vec3f(0.0)), 1.0));
}

@compute @workgroup_size(16, 16) fn resolveDistance(
  @builtin(workgroup_id) group: vec3u, @builtin(local_invocation_id) at: vec3u) {
  let probe = u32(probes.update.x) + group.x;
  let ray = tileRay(at.xy, 16u);
  var sum = vec3f(0.0);
  for (var i = 0u; i < texels; i++) {
    let texel = faceTexel(probe, i);
    let near = max(dot(texel.ray, ray), 0.0);
    if (near < 0.9) { continue; }
    let stored = f32(textureLoad(probeSurfaces, texel.at, 0).z) / 4096.0;
    // half floats hold the square of this
    let dist = select(200.0, min(stored, 200.0), stored > 0.0);
    sum += vec3f(dist, dist * dist, 1.0) * (pow(near, 120.0) * texel.solid);
  }
  textureStore(resolved, probeTile(probe) * 16u + at.xy, vec4f(sum.xy / max(sum.z, 1e-6), 0.0, 1.0));
}
`

/** what a material shows a probe: its diffuse colour, normal, distance and glow in one texel */
function surveyOutput(code: string) {
  let shader = code
  for (const entry of ['unlitMain', 'litMain']) {
    const at = shader.indexOf(`@fragment fn ${entry}(`)
    if (at < 0) throw new Error(`the material shader has no ${entry}`)
    shader = shader.replace(`@fragment fn ${entry}(`, `fn ${entry}Color(`)
    const open = shader.indexOf(') -> @location(0) vec4f', at)
    const head = shader.slice(at, open).replace('@builtin(front_facing) ', '')
    shader = shader.slice(0, at) + head + shader.slice(open).replace('@location(0) ', '')
  }
  return /* wgsl */ `${shader}
fn survey(in: VertexOut, front: bool, lit: bool) -> vec4u {
  let toEye = eyePosition() - in.world;
  let surf = evalSurface(in, normalize(in.normal) * select(-1.0, 1.0, front), normalize(toEye), vec2f(0.5));
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  let glow = select(surf.color.rgb, surf.emissive + surf.color.rgb * in.emissive, lit);
  let peak = max(glow.r, max(glow.g, glow.b));
  let diffuse = select(vec3f(0.0), surf.color.rgb * (1.0 - surf.metalness), lit);
  return vec4u(pack4x8unorm(vec4f(diffuse, 1.0)), pack2x16snorm(probeOctahedral(normalize(surf.normal))),
    // whole units: metal hands a bitcast float here the normal's bits
    u32(length(toEye) * 4096.0), pack4x8unorm(vec4f(glow / max(peak, 1e-6), log2(peak + 1.0) / 16.0)));
}
@fragment fn unlitMain(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4u { return survey(in, front, false); }
@fragment fn litMain(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4u { return survey(in, front, true); }
`
}

export class LightProbesGpu {
  private readonly surveys = new Map<number, number>()

  static async create(device: GPUDevice, lights: SceneLights) {
    const { code } = lights.withLights(kernelsWGSL)
    const visibility = GPUShaderStage.COMPUTE
    const input = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility, buffer: {} },
        { binding: 1, visibility, texture: { sampleType: 'uint' } },
        { binding: 2, visibility, texture: {} },
        { binding: 3, visibility, texture: {} },
        { binding: 4, visibility, sampler: {} },
        { binding: 5, visibility, buffer: { type: 'storage' } },
        { binding: 6, visibility, texture: { sampleType: 'depth' } },
      ],
    })
    const output = device.createBindGroupLayout({
      entries: [{ binding: 0, visibility, storageTexture: { format: 'rgba16float' } }],
    })
    const resolve = device.createShaderModule({
      label: 'light probes resolve',
      code:
        kernelsWGSL.slice(0, kernelsWGSL.indexOf('var<workgroup> parts')) + resolveWGSL,
    })
    const pipeline = (
      module: GPUShaderModule,
      entryPoint: string,
      bindGroupLayouts: GPUBindGroupLayout[],
    ) =>
      device.createComputePipelineAsync({
        layout: device.createPipelineLayout({ bindGroupLayouts }),
        compute: { module, entryPoint },
      })
    const [relight, light, distance] = await Promise.all([
      pipeline(
        device.createShaderModule({ label: 'light probes relight', code }),
        'relight',
        [input, ...lights.groupsWithLights(device, undefined, true)],
      ),
      pipeline(resolve, 'resolveLight', [input, output]),
      pipeline(resolve, 'resolveDistance', [input, output]),
    ])
    return new LightProbesGpu({ input, output, relight, light, distance })
  }

  private constructor(
    readonly pipelines: {
      input: GPUBindGroupLayout
      output: GPUBindGroupLayout
      relight: GPUComputePipeline
      light: GPUComputePipeline
      distance: GPUComputePipeline
    },
  ) {}

  /** every opaque material's variant for the capture, as the camera material list holds them */
  materials(ids: Set<number>) {
    const list = []
    for (const place of Array.from(ids)) {
      const value = recordOf(place)?.kind === 'material' && materialStore.get(place)
      if (!value || value.cameraMaterial || value.liquid || value.volume) continue
      if ((value.alpha !== 'opaque' && value.alpha !== 'mask') || value.transmission)
        continue
      let material = this.surveys.get(place)
      if (!material || !materialStore.get(material)) {
        material = materialStore.register(
          {
            ...value,
            cameraMaterial: { source: place, format: 'rgba32uint', code: surveyOutput },
          },
          { forEachDependency: (visit) => visit(place) },
        )
        this.surveys.set(place, material)
      }
      ids.add(material)
      list.push({ camera: surveyCamera, target: 0, place, material })
    }
    return list
  }
}
