import { environmentSkyWGSL } from './environmentGpu'
import type { SceneLights } from './sceneLights'

// the tile border wraps over the folded octahedron for bilinear filtering
const probesWGSL = /* wgsl */ `
const probeColumns = 16u;

struct ProbeVolume {
  centerFirst: vec4f,
  extentBlend: vec4f,
  countsGain: vec4f,
}
struct Probes {
  volumes: array<ProbeVolume, 4>,
  first: f32,
  volumeCount: f32,
  inverseExposure: f32,
  span: f32,
  grids: array<vec4f, 4>,
}

fn probeOctahedral(n: vec3f) -> vec2f {
  let p = n.xy / max(abs(n.x) + abs(n.y) + abs(n.z), 1e-6);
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
struct Indirect { diffuse: vec4f, glossy: vec4f, coverage: f32 }
fn bouncedLight(world: vec3f, n: vec3f, mirror: vec4f) -> Indirect {
  var glossy = vec4f(0.0);
  var sum = vec3f(0.0);
  var covered = 0.0;
  var sky = 0.0;
  let volumes = u32(probes.volumeCount);
  for (var v = 0u; v < volumes; v++) {
    if (covered >= 1.0) { break; }
    let volume = probes.volumes[v];
    let counts = volume.countsGain.xyz;
    if (counts.x <= 0.0) { continue; }
    let extent = volume.extentBlend.xyz;
    let outside = length(max(abs(world - volume.centerFirst.xyz) - extent, vec3f(0.0)));
    let share = (1.0 - smoothstep(0.0, max(0.0001, volume.extentBlend.w), outside)) * (1.0 - covered);
    if (share <= 0.0) { continue; }
    let cell = 2.0 * extent / counts;
    let halfVoxel = max(extent.x, max(extent.y, extent.z)) / probes.span;
    let low = volume.centerFirst.xyz - extent;
    let at = world + n * (0.08 * min(cell.x, min(cell.y, cell.z)));
    let p = clamp((at - low) / cell - 0.5, vec3f(0.0), counts - 1.0);
    let base = min(floor(p), max(counts - 2.0, vec3f(0.0)));
    let f = p - base;
    let texel = 8.0 / vec2f(textureDimensions(probeIrradiance));
    var light = vec4f(0.0);
    var weights = 0.0;
    var reflected = vec4f(0.0);
    var targetOffset = vec3f(0.0);
    if (mirror.w > 0.0) {
      let signRay = select(vec3f(-1.0), vec3f(1.0), mirror.xyz >= vec3f(0.0));
      let edge = (extent - (at - volume.centerFirst.xyz) * signRay) / max(abs(mirror.xyz), vec3f(1e-5));
      targetOffset = mirror.xyz * max(min(edge.x, min(edge.y, edge.z)), min(cell.x, cell.z));
    }
    // split the cell along its long diagonal. four probes suffice inside each tetrahedron.
    let x = vec3f(1.0, 0.0, 0.0);
    let y = x.zxy;
    let z = x.yzx;
    let top = select(select(z, y, f.y >= f.z), x, f.x >= max(f.y, f.z));
    let bottom = select(select(x, y, f.y <= f.x), z, f.z <= min(f.x, f.y));
    let hi = dot(f, top);
    let lo = dot(f, bottom);
    let mid = dot(f, 1.0 - top - bottom);
    let corner = array<vec3f, 4>(vec3f(0.0), top, 1.0 - bottom, vec3f(1.0));
    let bary = vec4f(1.0 - hi, hi - mid, mid - lo, lo);
    let taps = 4u;
    let lobe = 0.5 + probeOctahedral(n) * 0.375;
    for (var i = 0u; i < taps; i++) {
      let q = min(base + corner[i], counts - 1.0);
      let tile = vec2f(probeTile(u32(volume.centerFirst.w + q.x + counts.x * (q.y + counts.y * q.z))));
      let offset = at - (low + (q + 0.5) * cell);
      let dist = length(offset);
      let along = offset / max(dist, 1e-4);
      let facing = dot(along, n);
      let wrap = (1.0 - facing) * 0.5;
      var w = bary[i] * (wrap * wrap + 0.002);
      let step = texel * vec2f(0.5, 1.0);
      let depth = textureSampleLevel(probeDistance, probeSampler, (tile + 0.5 + probeOctahedral(along) * 0.4375) * step, 0.0);
      if (dist * depth.w > depth.x) {
        let reach = depth.xy / depth.w;
        let variance = max(reach.y - reach.x * reach.x, halfVoxel * halfVoxel / 3.0);
        // a voxel hit lies on its front face. project half a voxel onto the ray
        // so a receiver grazing its own plane does not shadow itself.
        let past = max(0.0, dist - reach.x - halfVoxel / max(abs(facing), 0.2));
        let seen = variance / (variance + past * past);
        w *= max(mix(1.0, seen, depth.w), 1e-6);
      }
      light += textureSampleLevel(probeIrradiance, probeSampler, (tile + lobe) * texel, 0.0) * w;
      if (mirror.w > 0.0) {
        let uv = (tile + 0.5 + probeOctahedral(offset + targetOffset) * 0.4375) * step;
        reflected += textureSampleLevel(probeDistance, probeSampler, uv + vec2f(0.5, 0.0), 0.0) * w;
      }
      weights += w;
    }
    sum += light.rgb / weights * volume.countsGain.w * share;
    sky += light.a / weights * share;
    glossy += reflected * (share / weights) * vec4f(vec3f(volume.countsGain.w), 1.0);
    covered += share;
  }
  return Indirect(vec4f(sum, saturate(covered - sky)), glossy, covered);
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

const probeDataWGSL = /* wgsl */ `
${probesWGSL}
struct ProbeSample {
  coefficients: array<vec4f, 9>,
  rays: array<vec2u, 256>,
}
@group(0) @binding(0) var<uniform> probes: Probes;
@group(0) @binding(1) var<storage, read> field: array<u32>;
@group(0) @binding(2) var probeIrradiance: texture_2d<f32>;
@group(0) @binding(3) var probeDistance: texture_2d<f32>;
@group(0) @binding(4) var probeSampler: sampler;
@group(0) @binding(5) var<storage, read_write> probeLight: array<ProbeSample>;
`

const kernelsWGSL = /* wgsl */ `
${probeDataWGSL}
${bouncedLightWGSL}
${environmentSkyWGSL(true).replaceAll('frame.', 'scene_frame.').replaceAll('environmentSampler', 'probeSampler')}
@group(1) @binding(0) var<uniform> environment: EnvironmentFrame;
@group(1) @binding(1) var skyFaces: texture_cube<f32>;

fn daylight(d: vec3f) -> vec3f {
  let horizon = scene_frame.skyHorizon.rgb;
  let ground = sqrt(saturate(-d.y));
  let sky = smoothstep(0.0, 0.68, d.y);
  let gradient = horizon + ground * (scene_frame.skyGround.rgb - horizon)
    + sky * (scene_frame.skyZenith.rgb - horizon);
  return environmentSky(d, gradient, 0.0) * scene_frame.displayParams.x * scene_frame.displayParams.y;
}

struct Grid { size: vec3i, first: u32, center: vec3f, scale: f32 }
struct Hit { surface: u32, distance: f32 }

fn voxel(grid: Grid, cell: vec3i) -> u32 {
  let index = cell.x + grid.size.x * (cell.y + grid.size.y * cell.z);
  return field[grid.first + u32(index)];
}

// a moving surface can cross a lattice point. seek the nearest clear cell
// within the probe's own region, without relocating its neighbours.
fn relocate(grid: Grid, point: vec3f, radius: vec3f) -> vec3f {
  let start = (point - grid.center) * grid.scale + vec3f(grid.size) * 0.5;
  let base = vec3i(floor(start));
  if (voxel(grid, base) == 0u) { return vec3f(0.0); }
  var best = vec3f(0.0);
  var cost = 1e6;
  for (var i = 0u; i < 6u; i++) {
    let axis = i / 2u;
    var dir = vec3i(0);
    dir[axis] = select(-1, 1, (i & 1u) == 0u);
    for (var j = 1; f32(j) <= radius[axis] * grid.scale; j++) {
      let cell = base + dir * j;
      if (voxel(grid, cell) != 0u) { continue; }
      let delta = vec3f(cell) + 0.5 - start;
      let score = dot(delta, delta) + select(4.0, 0.0, voxel(grid, cell + dir) == 0u);
      if (score < cost) { best = delta; cost = score; }
      break;
    }
  }
  return best / grid.scale;
}

// walk successive cell boundaries. a ray leaving the field sees the sky.
fn trace(grid: Grid, world: vec3f, dir: vec3f, limit: f32) -> Hit {
  let start = (world - grid.center) * grid.scale + vec3f(grid.size) * 0.5;
  let positive = dir >= vec3f(0.0);
  let axis = select(vec3i(-1), vec3i(1), positive);
  let stride = 1.0 / max(abs(dir), vec3f(1e-6));
  var crossing = abs(select(vec3f(0.0), vec3f(1.0), positive) - fract(start)) * stride;
  var cell = vec3i(floor(start));
  var t = 0.0;
  let end = limit * grid.scale;
  while (all(cell >= vec3i(0)) && all(cell < grid.size) && t < end) {
    let hit = voxel(grid, cell);
    if (hit != 0u) { return Hit(hit, max(0.001, t / grid.scale)); }
    t = min(crossing.x, min(crossing.y, crossing.z));
    let advance = crossing <= vec3f(t);
    cell += select(vec3i(0), axis, advance);
    crossing += select(vec3f(0.0), stride, advance);
  }
  return Hit(0u, 200.0);
}

fn radiance(grid: Grid, center: vec3f, d: vec3f, hit: Hit) -> vec3f {
  let word = hit.surface;
  let tint = vec3f((vec3u(word) >> vec3u(0u, 5u, 10u)) & vec3u(31u)) / 31.0;
  let color = tint * tint;
  let power = (word >> 25u) & 63u;
  if (power > 0u) { return color * exp2(f32(power) * 0.25 - 8.0) * probes.inverseExposure; }
  let oct = vec2f((vec2u(word) >> vec2u(15u, 20u)) & vec2u(31u));
  let normal = probeRay(oct * (2.0 / 31.0) - 1.0);
  let n = select(normal, -normal, dot(normal, d) > 0.0);
  let world = center + d * hit.distance;
  let previous = bouncedLight(world, n, vec4f(0.0)).diffuse;
  let hemi = mix(scene_frame.skyGround.rgb, scene_frame.skyZenith.rgb, n.y * 0.5 + 0.5);
  var light = previous.rgb + (1.0 - previous.a) * scene_frame.ambient.rgb * scene_frame.ambient.w
    * select(vec3f(1.0), hemi, scene_frame.viewportParams.w > 0.5);
  let origin = world + n * (0.78 / grid.scale);
  let suns = u32(scene_frame.renderParams.z);
  for (var l = 0u; l < scene_lightCount(); l++) {
    if (l < suns) {
      let sun = scene_frame.dirLights[l];
      let axis = sun.dirIlluminance.xyz;
      let nl = dot(axis, n);
      if (nl <= 0.0) { continue; }
      if (l == 0u && scene_frame.sunShadowParams.x > 0.0 && trace(grid, origin, axis, 200.0).surface != 0u) { continue; }
      light += sun.colorAngular.rgb * (sun.dirIlluminance.w * nl);
    } else {
      let lamp = scene_light(l, world);
      let nl = dot(lamp.direction, n);
      if (nl <= 0.0 || !any(lamp.color > vec3f(0.0))) { continue; }
      let delta = scene_lights[l - suns].posRange.xyz - origin;
      let reach = length(delta);
      if (trace(grid, origin, delta / max(0.001, reach), reach).surface == 0u) {
        light += lamp.color * nl;
      }
    }
  }
  return color * light / 3.14159265;
}

var<workgroup> displacement: vec3f;
var<workgroup> parts: array<array<vec4f, 9>, 64>;

@compute @workgroup_size(64) fn relight(
  @builtin(workgroup_id) group: vec3u, @builtin(local_invocation_index) lane: u32) {
  let probe = u32(probes.first) + group.x;
  let volumes = u32(probes.volumeCount);
  var v = 0u;
  for (; v < volumes; v++) {
    let volume = probes.volumes[v];
    let first = u32(volume.centerFirst.w);
    let n = vec3u(volume.countsGain.xyz);
    if (probe >= first && probe < first + n.x * n.y * n.z) { break; }
  }
  if (v == volumes) { return; }
  let volume = probes.volumes[v];
  let dims = probes.grids[v];
  let extent = volume.extentBlend.xyz;
  let grid = Grid(vec3i(dims.xyz), u32(dims.w), volume.centerFirst.xyz, probes.span * 0.5 / max(extent.x, max(extent.y, extent.z)));
  let i = probe - u32(volume.centerFirst.w);
  let n = vec3u(volume.countsGain.xyz);
  let q = vec3f(f32(i % n.x), f32((i / n.x) % n.y), f32(i / (n.x * n.y)));
  let point = grid.center + (2.0 * (q + 0.5) / volume.countsGain.xyz - 1.0) * extent;
  if (lane == 0u) { displacement = relocate(grid, point, extent / volume.countsGain.xyz); }
  workgroupBarrier();
  let center = point + displacement;
  var c: array<vec4f, 9>;
  for (var j = lane; j < 256u; j += 64u) {
    let uv = (vec2f(vec2u(j % 16u, j / 16u)) + 0.5) * 0.125 - 1.0;
    let d = probeRay(uv);
    let hit = trace(grid, center, d, 200.0);
    let jacobian = dot(abs(d), vec3f(1.0));
    let weight = jacobian * jacobian * jacobian / 64.0;
    // integrate sky visibility with the same directional basis as the indirect light.
    var incident = vec3f(0.0);
    var light = vec4f(0.0, 0.0, 0.0, weight / 3.14159265);
    if (hit.surface != 0u) {
      incident = min(radiance(grid, center, d, hit), vec3f(64512.0));
      light = vec4f(incident * weight, 0.0);
    } else if (scene_frame.displayParams.y > 0.0) {
      light = vec4f(daylight(d) * weight, light.a);
    }
    // visibility moments are relative to the unchanged interpolation lattice.
    let dist = select(hit.distance, clamp(hit.distance + dot(displacement, d), 0.001, 199.875), hit.surface != 0u);
    probeLight[probe].rays[j] = vec2u(pack2x16float(incident.rg), pack2x16float(vec2f(incident.b, dist)));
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
  var sum = vec4f(0.0);
  for (var j = 0u; j < 64u; j++) { sum += parts[j][lane]; }
  probeLight[probe].coefficients[lane] = sum;
}
`

const resolveWGSL = /* wgsl */ `
@group(1) @binding(0) var resolved: texture_storage_2d<rgba16float, write>;
@group(1) @binding(1) var moments: texture_storage_2d<rgba16float, write>;

fn tileRay(at: vec2u, size: u32) -> vec3f {
  var p = (vec2f(at) + 0.5 - f32(size) * 0.5) / (f32(size) * 0.5 - 1.0);
  if (abs(p.x) > 1.0) { p = vec2f(sign(p.x) * 2.0 - p.x, -p.y); }
  if (abs(p.y) > 1.0) { p = vec2f(-p.x, sign(p.y) * 2.0 - p.y); }
  return probeRay(p);
}

@compute @workgroup_size(8, 8) fn resolveLight(
  @builtin(workgroup_id) group: vec3u, @builtin(local_invocation_id) at: vec3u) {
  let probe = u32(probes.first) + group.x;
  let n = tileRay(at.xy, 8u);
  let c = probeLight[probe].coefficients;
  let lux = 3.141593 * 0.282095 * c[0]
    + 2.094395 * 0.488603 * (n.y * c[1] + n.z * c[2] + n.x * c[3])
    + 0.785398 * (1.092548 * (n.x * n.y * c[4] + n.y * n.z * c[5] + n.x * n.z * c[7])
      + 0.315392 * (3.0 * n.z * n.z - 1.0) * c[6] + 0.546274 * (n.x * n.x - n.y * n.y) * c[8]);
  let tile = probeTile(probe);
  textureStore(resolved, tile * 8u + at.xy, vec4f(clamp(lux.rgb, vec3f(0.0), vec3f(64512.0)), saturate(lux.a)));
  for (var j = 0u; j < 4u; j++) {
    let pixel = at.xy * 2u + vec2u(j % 2u, j / 2u);
    let uv = (probeOctahedral(tileRay(pixel, 16u)) + 1.0) * 8.0 - 0.5;
    let base = vec2i(floor(uv));
    let f = fract(uv);
    var sum = vec2f(0.0);
    var reflection = vec4f(0.0);
    for (var k = 0u; k < 4u; k++) {
      let corner = vec2i(i32(k % 2u), i32(k / 2u));
      let p = clamp(base + corner, vec2i(0), vec2i(15));
      let packed = probeLight[probe].rays[p.x + p.y * 16];
      let ray = vec4f(unpack2x16float(packed.x), unpack2x16float(packed.y));
      let dist = ray.w;
      let w = mix(1.0 - f, f, vec2f(corner));
      // condition both moments on hits. even a tiny fraction of sky would
      // otherwise pull a near wall's mean distance out to the far plane.
      let hit = select(0.0, 1.0, dist < 200.0);
      sum += vec2f(dist, dist * dist) * (hit * w.x * w.y);
      reflection += vec4f(ray.rgb, hit) * w.x * w.y;
    }
    // both halves share the same folded border. misses keep the distant environment.
    textureStore(moments, tile * 16u + pixel, vec4f(sum, 0.0, reflection.w));
    textureStore(moments, tile * 16u + pixel + vec2u(probeColumns * 16u, 0u), reflection);
  }
}
`

// rasterize along each axis without a depth test so overlapping surfaces
// survive. an atomic cell keeps a single coherent material and normal.
const survey = /* wgsl */ `
struct Capture {
  centerScale: vec4f,
  sizeAxis: vec4f,
}
@group(3) @binding(0) var<uniform> capture: Capture;
@group(3) @binding(1) var<storage, read_write> voxels: array<atomic<u32>>;

fn deposit(in: VertexOut, lit: bool) -> u32 {
  let screen = in.clip.xy / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, normalize(in.normal), normalize(eyePosition() - in.world), screen);
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  let size = capture.sizeAxis.xyz;
  let pos = (in.world - capture.centerScale.xyz) * capture.centerScale.w + size * 0.5;
  if (any(pos < vec3f(0.0)) || any(pos >= size)) { discard; }
  let cell = vec3u(pos);
  let index = cell.x + u32(size.x) * (cell.y + u32(size.y) * cell.z);
  let glow = select(surf.color.rgb, surf.emissive + surf.color.rgb * in.emissive, lit);
  let peak = max(glow.r, max(glow.g, glow.b));
  let diffuse = surf.color.rgb * (1.0 - surf.metalness) * surf.occlusion;
  let emitter = peak >= 0.005;
  let light = select(diffuse, glow / max(peak, 1e-6), emitter);
  let power = select(0u, u32(clamp(round(log2(max(peak, 1e-6)) * 4.0 + 32.0), 1.0, 63.0)), emitter);
  let rgb = vec3u(round(sqrt(saturate(light)) * 31.0));
  let n = surf.normal;
  let p = n.xy / max(1e-6, dot(abs(n), vec3f(1.0)));
  let folded = (1.0 - abs(p.yx)) * select(vec2f(-1.0), vec2f(1.0), p >= vec2f(0.0));
  let oct = vec2u(round((select(folded, p, n.z >= 0.0) + 1.0) * 15.5));
  let word = rgb.r | (rgb.g << 5u) | (rgb.b << 10u) | (oct.x << 15u) | (oct.y << 20u)
    | (power << 25u) | 0x80000000u;
  atomicMax(&voxels[index], word);
  return 0u;
}
@fragment fn captureUnlit(in: VertexOut) -> @location(0) u32 { return deposit(in, false); }
@fragment fn captureLit(in: VertexOut) -> @location(0) u32 { return deposit(in, true); }
`

export class LightProbesGpu {
  readonly survey = survey

  static async create(device: GPUDevice, lights: SceneLights) {
    const { code } = lights.withLights(kernelsWGSL)
    const visibility = GPUShaderStage.COMPUTE
    const input = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility, buffer: {} },
        { binding: 1, visibility, buffer: { type: 'read-only-storage' } },
        { binding: 2, visibility, texture: {} },
        { binding: 3, visibility, texture: {} },
        { binding: 4, visibility, sampler: {} },
        { binding: 5, visibility, buffer: { type: 'storage' } },
      ],
    })
    const sky = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility, buffer: {} },
        { binding: 1, visibility, texture: { viewDimension: 'cube' } },
      ],
    })
    const output = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility, storageTexture: { format: 'rgba16float' } },
        { binding: 1, visibility, storageTexture: { format: 'rgba16float' } },
      ],
    })
    const capture = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility: GPUShaderStage.FRAGMENT, buffer: {} },
        { binding: 1, visibility: GPUShaderStage.FRAGMENT, buffer: { type: 'storage' } },
      ],
    })
    const resolve = device.createShaderModule({
      label: 'light probes resolve',
      code: probeDataWGSL + resolveWGSL,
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
    const [relight, light] = await Promise.all([
      pipeline(
        device.createShaderModule({ label: 'light probes relight', code }),
        'relight',
        [input, ...lights.groupsWithLights(device, sky, true)],
      ),
      pipeline(resolve, 'resolveLight', [input, output]),
    ])
    return new LightProbesGpu({ input, output, capture, relight, light })
  }

  private constructor(
    readonly pipelines: {
      input: GPUBindGroupLayout
      output: GPUBindGroupLayout
      relight: GPUComputePipeline
      light: GPUComputePipeline
      capture: GPUBindGroupLayout
    },
  ) {}
}
