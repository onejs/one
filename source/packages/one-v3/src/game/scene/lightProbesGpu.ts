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
  return vec2u(probe & (probeColumns - 1u), probe >> 4u);
}
`

/** light bounced onto a point inside a volume of probes, and how much of it the volume decides */
const bouncedLightDiffuseWGSL = /* wgsl */ `
struct IndirectDiffuse { diffuse: vec4f, coverage: f32 }
struct ProbeTapDiffAcc { light: vec4f, weights: f32 }

fn probeTapDiffuse(
  acc: ProbeTapDiffAcc, bi: f32, q: vec3f, volumeFirst: f32, counts: vec3f,
  atLocal: vec3f, cell: vec3f, n: vec3f, halfVoxel: f32, minVar: f32,
  lobeTexel: vec2f, texel: vec2f, step: vec2f, stepHalf: vec2f, step4375: vec2f,
) -> ProbeTapDiffAcc {
  let tile = vec2f(probeTile(u32(volumeFirst + q.x + counts.x * (q.y + counts.y * q.z))));
  let offset = atLocal - q * cell;
  let distSq = dot(offset, offset);
  let invDist = inverseSqrt(max(distSq, 1e-8));
  let dist = distSq * invDist;
  let depth = textureSampleLevel(probeDistance, probeSampler, tile * step + stepHalf + probeOctahedral(offset) * step4375, 0.0);
  let irr = textureSampleLevel(probeIrradiance, probeSampler, tile * texel + lobeTexel, 0.0);
  let facing = dot(offset, n) * invDist;
  let wrap = (1.0 - facing) * 0.5;
  var w = bi * (wrap * wrap + 0.002);
  let dw = depth.w;
  // a voxel hit lies on its front face. project half a voxel onto the ray
  // so a receiver grazing its own plane does not shadow itself.
  let past = (dist - halfVoxel / max(abs(facing), 0.2)) * dw - depth.x;
  if (past > 0.0) {
    let v = max(depth.y * dw - depth.x * depth.x, minVar * dw * dw);
    let seen = v / (v + past * past);
    w *= max(mix(1.0, seen, dw), 1e-6);
  }
  return ProbeTapDiffAcc(acc.light + irr * w, acc.weights + w);
}

fn sampleProbeVolumeDiffuse(
  volume: ProbeVolume, world: vec3f, n: vec3f, covered: f32,
) -> IndirectDiffuse {
  let counts = volume.countsGain.xyz;
  if (counts.x <= 0.0) { return IndirectDiffuse(vec4f(0.0), 0.0); }
  let extent = volume.extentBlend.xyz;
  let over = max(abs(world - volume.centerFirst.xyz) - extent, vec3f(0.0));
  let overSq = dot(over, over);
  let blend = max(0.0001, volume.extentBlend.w);
  if (overSq >= blend * blend) { return IndirectDiffuse(vec4f(0.0), 0.0); }
  let fade = select(smoothstep(0.0, blend, sqrt(overSq)), 0.0, overSq <= 0.0);
  let share = (1.0 - fade) * (1.0 - covered);
  if (share <= 0.0) { return IndirectDiffuse(vec4f(0.0), 0.0); }
  let texel = 8.0 / vec2f(textureDimensions(probeIrradiance));
  let lobeTexel = (0.5 + probeOctahedral(n) * 0.375) * texel;
  let step = texel * vec2f(0.5, 1.0);
  let stepHalf = step * 0.5;
  let step4375 = step * 0.4375;
  let cell = 2.0 * extent / counts;
  let invCell = 1.0 / cell;
  let halfVoxel = max(extent.x, max(extent.y, extent.z)) / probes.span;
  let minVar = halfVoxel * halfVoxel * (1.0 / 3.0);
  let low = volume.centerFirst.xyz - extent;
  let at = world + n * (0.08 * min(cell.x, min(cell.y, cell.z)));
  let atLocal = at - low - 0.5 * cell;
  let maxQ = counts - 1.0;
  let p = clamp(atLocal * invCell, vec3f(0.0), maxQ);
  let base = min(floor(p), max(counts - 2.0, vec3f(0.0)));
  let f = p - base;
  // split the cell along its long diagonal. four probes suffice inside each tetrahedron.
  let x = vec3f(1.0, 0.0, 0.0);
  let y = x.zxy;
  let z = x.yzx;
  let top = select(select(z, y, f.y >= f.z), x, f.x >= max(f.y, f.z));
  let bottom = select(select(x, y, f.y <= f.x), z, f.z <= min(f.x, f.y));
  let hi = dot(f, top);
  let lo = dot(f, bottom);
  let mid = dot(f, 1.0 - top - bottom);
  var acc = ProbeTapDiffAcc(vec4f(0.0), 0.0);
  acc = probeTapDiffuse(acc, 1.0 - hi, base, volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375);
  acc = probeTapDiffuse(acc, hi - mid, min(base + top, maxQ), volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375);
  acc = probeTapDiffuse(acc, mid - lo, min(base + (1.0 - bottom), maxQ), volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375);
  acc = probeTapDiffuse(acc, lo, min(base + vec3f(1.0), maxQ), volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375);
  let invW = 1.0 / acc.weights;
  return IndirectDiffuse(
    vec4f(acc.light.rgb * (invW * volume.countsGain.w * share), acc.light.a * (invW * share)),
    share,
  );
}

fn bouncedLightDiffuse(world: vec3f, n: vec3f) -> IndirectDiffuse {
  let volumes = u32(probes.volumeCount);
  if (volumes == 0u) { return IndirectDiffuse(vec4f(0.0), 0.0); }
  // constant-index volume 0 keeps its uniform fields in constant registers on Metal
  let r0 = sampleProbeVolumeDiffuse(probes.volumes[0], world, n, 0.0);
  var sum = r0.diffuse.rgb;
  var sky = r0.diffuse.a;
  var covered = r0.coverage;
  if (volumes > 1u && covered < 1.0) {
    for (var v = 1u; v < volumes; v++) {
      if (covered >= 1.0) { break; }
      let rv = sampleProbeVolumeDiffuse(probes.volumes[v], world, n, covered);
      sum += rv.diffuse.rgb;
      sky += rv.diffuse.a;
      covered += rv.coverage;
    }
  }
  return IndirectDiffuse(vec4f(sum, saturate(covered - sky)), covered);
}
`

const bouncedLightWGSL = /* wgsl */ `
${bouncedLightDiffuseWGSL}
struct Indirect { diffuse: vec4f, glossy: vec4f, coverage: f32 }
struct ProbeTapAcc { light: vec4f, reflected: vec4f, weights: f32 }

fn probeTap(
  acc: ProbeTapAcc, bi: f32, q: vec3f, volumeFirst: f32, counts: vec3f,
  atLocal: vec3f, cell: vec3f, n: vec3f, halfVoxel: f32, minVar: f32,
  lobeTexel: vec2f, texel: vec2f, step: vec2f, stepHalf: vec2f, step4375: vec2f,
  hasMirror: bool, targetOffset: vec3f,
) -> ProbeTapAcc {
  let tile = vec2f(probeTile(u32(volumeFirst + q.x + counts.x * (q.y + counts.y * q.z))));
  let offset = atLocal - q * cell;
  let distSq = dot(offset, offset);
  let invDist = inverseSqrt(max(distSq, 1e-8));
  let dist = distSq * invDist;
  let depth = textureSampleLevel(probeDistance, probeSampler, tile * step + stepHalf + probeOctahedral(offset) * step4375, 0.0);
  let irr = textureSampleLevel(probeIrradiance, probeSampler, tile * texel + lobeTexel, 0.0);
  var reflSample = vec4f(0.0);
  if (hasMirror) {
    let uv = tile * step + stepHalf + probeOctahedral(offset + targetOffset) * step4375;
    reflSample = textureSampleLevel(probeDistance, probeSampler, uv + vec2f(0.5, 0.0), 0.0);
  }
  let facing = dot(offset, n) * invDist;
  let wrap = (1.0 - facing) * 0.5;
  var w = bi * (wrap * wrap + 0.002);
  let dw = depth.w;
  let past = (dist - halfVoxel / max(abs(facing), 0.2)) * dw - depth.x;
  if (past > 0.0) {
    let v = max(depth.y * dw - depth.x * depth.x, minVar * dw * dw);
    let seen = v / (v + past * past);
    w *= max(mix(1.0, seen, dw), 1e-6);
  }
  return ProbeTapAcc(acc.light + irr * w, acc.reflected + reflSample * w, acc.weights + w);
}

fn sampleProbeVolume(
  volume: ProbeVolume, world: vec3f, n: vec3f, mirror: vec4f, hasMirror: bool, covered: f32,
) -> Indirect {
  let counts = volume.countsGain.xyz;
  if (counts.x <= 0.0) { return Indirect(vec4f(0.0), vec4f(0.0), 0.0); }
  let extent = volume.extentBlend.xyz;
  let over = max(abs(world - volume.centerFirst.xyz) - extent, vec3f(0.0));
  let overSq = dot(over, over);
  let blend = max(0.0001, volume.extentBlend.w);
  if (overSq >= blend * blend) { return Indirect(vec4f(0.0), vec4f(0.0), 0.0); }
  let fade = select(smoothstep(0.0, blend, sqrt(overSq)), 0.0, overSq <= 0.0);
  let share = (1.0 - fade) * (1.0 - covered);
  if (share <= 0.0) { return Indirect(vec4f(0.0), vec4f(0.0), 0.0); }
  let texel = 8.0 / vec2f(textureDimensions(probeIrradiance));
  let lobeTexel = (0.5 + probeOctahedral(n) * 0.375) * texel;
  let step = texel * vec2f(0.5, 1.0);
  let stepHalf = step * 0.5;
  let step4375 = step * 0.4375;
  let cell = 2.0 * extent / counts;
  let invCell = 1.0 / cell;
  let halfVoxel = max(extent.x, max(extent.y, extent.z)) / probes.span;
  let minVar = halfVoxel * halfVoxel * (1.0 / 3.0);
  let low = volume.centerFirst.xyz - extent;
  let at = world + n * (0.08 * min(cell.x, min(cell.y, cell.z)));
  let atLocal = at - low - 0.5 * cell;
  let maxQ = counts - 1.0;
  let p = clamp(atLocal * invCell, vec3f(0.0), maxQ);
  let base = min(floor(p), max(counts - 2.0, vec3f(0.0)));
  let f = p - base;
  var targetOffset = vec3f(0.0);
  if (hasMirror) {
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
  var acc = ProbeTapAcc(vec4f(0.0), vec4f(0.0), 0.0);
  acc = probeTap(acc, 1.0 - hi, base, volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375, hasMirror, targetOffset);
  acc = probeTap(acc, hi - mid, min(base + top, maxQ), volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375, hasMirror, targetOffset);
  acc = probeTap(acc, mid - lo, min(base + (1.0 - bottom), maxQ), volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375, hasMirror, targetOffset);
  acc = probeTap(acc, lo, min(base + vec3f(1.0), maxQ), volume.centerFirst.w, counts, atLocal, cell, n, halfVoxel, minVar, lobeTexel, texel, step, stepHalf, step4375, hasMirror, targetOffset);
  let invW = 1.0 / acc.weights;
  return Indirect(
    vec4f(acc.light.rgb * (invW * volume.countsGain.w * share), acc.light.a * (invW * share)),
    acc.reflected * (share * invW) * vec4f(vec3f(volume.countsGain.w), 1.0),
    share,
  );
}

fn bouncedLight(world: vec3f, n: vec3f, mirror: vec4f) -> Indirect {
  let volumes = u32(probes.volumeCount);
  if (volumes == 0u) { return Indirect(vec4f(0.0), vec4f(0.0), 0.0); }
  let hasMirror = mirror.w > 0.0;
  // constant-index volume 0 keeps its uniform fields in constant registers on Metal
  let r0 = sampleProbeVolume(probes.volumes[0], world, n, mirror, hasMirror, 0.0);
  var sum = r0.diffuse.rgb;
  var sky = r0.diffuse.a;
  var glossy = r0.glossy;
  var covered = r0.coverage;
  if (volumes > 1u && covered < 1.0) {
    for (var v = 1u; v < volumes; v++) {
      if (covered >= 1.0) { break; }
      let rv = sampleProbeVolume(probes.volumes[v], world, n, mirror, hasMirror, covered);
      sum += rv.diffuse.rgb;
      sky += rv.diffuse.a;
      glossy += rv.glossy;
      covered += rv.coverage;
    }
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
${bouncedLightDiffuseWGSL}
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

struct Grid { size: vec3i, first: u32, occFirst: u32, center: vec3f, scale: f32, bSize: vec3u }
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

// two-level 4x4x4 64-bit brick dda skips empty regions in one step and tests bits in registers.
fn traceBrick(grid: Grid, world: vec3f, dir: vec3f, limit: f32, wantHit: bool) -> Hit {
  let start = (world - grid.center) * grid.scale + vec3f(grid.size) * 0.5;
  let uSize = vec3u(grid.size);
  let cell0 = vec3i(floor(start));
  if (!all(vec3u(cell0) < uSize)) { return Hit(0u, 200.0); }
  let positive = dir >= vec3f(0.0);
  let axis = select(vec3i(-1), vec3i(1), positive);
  let posF = select(vec3f(0.0), vec3f(1.0), positive);
  let stride = 1.0 / max(abs(dir), vec3f(1e-6));
  let signedStride = select(-stride, stride, positive);
  let brickStride = stride * 4.0;
  let bSize = grid.bSize;
  let bSy = i32(bSize.x);
  let bSz = bSy * i32(bSize.y);
  var brick = cell0 >> vec3u(2u);
  var bCross = abs(posF - fract(start * 0.25)) * brickStride;
  var bIdx = brick.x + bSy * brick.y + bSz * brick.z;
  let bStep = vec3i(axis.x, axis.y * bSy, axis.z * bSz);
  let bitStep = vec3i(axis.x, axis.y * 4, axis.z * 16);
  var t = 0.0;
  let end = limit * grid.scale;
  while (all(vec3u(brick) < bSize) && t < end) {
    let occAt = grid.occFirst + u32(bIdx) * 2u;
    let lo = field[occAt];
    let hi = field[occAt + 1u];
    let bNext = min(bCross.x, min(bCross.y, bCross.z));
    if ((lo | hi) != 0u) {
      let fineLimit = min(end, bNext);
      let bMin = brick * 4;
      var lCell = clamp(vec3i(floor(start + dir * t)) - bMin, vec3i(0), vec3i(3));
      var bBit = lCell.x + lCell.y * 4 + lCell.z * 16;
      var fCross = (vec3f(bMin + lCell) + posF - start) * signedStride;
      var ft = t;
      // a ray crosses at most ten cells of a brick. an invalid position crosses none, and an
      // endless loop here locks up the whole phone's gpu.
      for (var step = 0u; step < 12u; step++) {
        let w = select(lo, hi, bBit >= 32);
        if ((w & (1u << (u32(bBit) & 31u))) != 0u) {
          if (!wantHit) { return Hit(1u, 0.0); }
          return Hit(voxel(grid, bMin + lCell), max(0.001, ft / grid.scale));
        }
        ft = min(fCross.x, min(fCross.y, fCross.z));
        if (ft >= fineLimit) { break; }
        let adv = fCross <= vec3f(ft);
        lCell += select(vec3i(0), axis, adv);
        if (!all(vec3u(lCell) < vec3u(4u))) { break; }
        bBit += dot(select(vec3i(0), bitStep, adv), vec3i(1));
        fCross += select(vec3f(0.0), stride, adv);
      }
    }
    t = bNext;
    let bAdv = bCross <= vec3f(bNext);
    brick += select(vec3i(0), axis, bAdv);
    bIdx += dot(select(vec3i(0), bStep, bAdv), vec3i(1));
    bCross += select(vec3f(0.0), brickStride, bAdv);
  }
  return Hit(0u, 200.0);
}

fn trace(grid: Grid, world: vec3f, dir: vec3f, limit: f32) -> Hit {
  return traceBrick(grid, world, dir, limit, true);
}

fn occluded(grid: Grid, world: vec3f, dir: vec3f, limit: f32) -> bool {
  return traceBrick(grid, world, dir, limit, false).surface != 0u;
}

// 7,580 bytes total workgroup storage, under WebGPU's 16,384 byte default limit
var<workgroup> displacement: vec3f;
var<workgroup> wgRayLight: array<vec4f, 256>;
var<workgroup> wgPart: array<vec4f, 144>;
var<workgroup> wgPosRange: array<vec4f, 32>;
var<workgroup> wgColorFlux: array<vec4f, 32>;
var<workgroup> wgExtraIds: array<u32, 32>;
var<workgroup> wgPointCount: atomic<u32>;
var<workgroup> wgExtraCount: atomic<u32>;
var<workgroup> wgOverflow: atomic<u32>;

fn shBasis(k: u32, d: vec3f) -> f32 {
  switch k {
    case 0u: { return 0.282095; }
    case 1u: { return 0.488603 * d.y; }
    case 2u: { return 0.488603 * d.z; }
    case 3u: { return 0.488603 * d.x; }
    case 4u: { return 1.092548 * d.x * d.y; }
    case 5u: { return 1.092548 * d.y * d.z; }
    case 6u: { return 0.315392 * (3.0 * d.z * d.z - 1.0); }
    case 7u: { return 1.092548 * d.x * d.z; }
    default: { return 0.546274 * (d.x * d.x - d.y * d.y); }
  }
}

fn radiance(
  grid: Grid, center: vec3f, d: vec3f, hit: Hit,
  pointTotal: u32, extraTotal: u32, overflow: bool, locals: u32,
) -> vec3f {
  let word = hit.surface;
  let tint = vec3f((vec3u(word) >> vec3u(0u, 5u, 10u)) & vec3u(31u)) / 31.0;
  let color = tint * tint;
  let power = (word >> 25u) & 63u;
  if (power > 0u) { return color * exp2(f32(power) * 0.25 - 8.0) * probes.inverseExposure; }
  let oct = vec2f((vec2u(word) >> vec2u(15u, 20u)) & vec2u(31u));
  let normal = probeRay(oct * (2.0 / 31.0) - 1.0);
  let n = select(normal, -normal, dot(normal, d) > 0.0);
  let world = center + d * hit.distance;
  let previous = bouncedLightDiffuse(world, n).diffuse;
  let hemi = mix(scene_frame.skyGround.rgb, scene_frame.skyZenith.rgb, n.y * 0.5 + 0.5);
  var light = previous.rgb + (1.0 - previous.a) * scene_frame.ambient.rgb * scene_frame.ambient.w
    * select(vec3f(1.0), hemi, scene_frame.viewportParams.w > 0.5);
  let origin = world + n * (0.78 / grid.scale);
  let suns = u32(scene_frame.renderParams.z);
  for (var l = 0u; l < suns; l++) {
    let sun = scene_frame.dirLights[l];
    let axis = sun.dirIlluminance.xyz;
    let nl = dot(axis, n);
    if (nl <= 0.0) { continue; }
    if (l == 0u && scene_frame.sunShadowParams.x > 0.0 && occluded(grid, origin, axis, 200.0)) { continue; }
    light += sun.colorAngular.rgb * (sun.dirIlluminance.w * nl);
  }
  // probe visibility traces the voxel field directly, so evaluate shadowless local lights inline
  // without paying for shadow-atlas sampling or out-of-range/back-facing work.
  if (!overflow) {
    for (var li = 0u; li < pointTotal; li++) {
      let pr = wgPosRange[li];
      let offset = pr.xyz - world;
      let distSq = dot(offset, offset);
      let range = pr.w;
      let rangeSq = range * range;
      let safeSq = max(distSq, 1e-4);
      if (safeSq >= rangeSq) { continue; }
      let rawDot = dot(offset, n);
      if (rawDot <= 0.0) { continue; }
      let invDist = inverseSqrt(safeSq);
      let nl = rawDot * invDist;
      let r2 = safeSq / rangeSq;
      let window = clamp(1.0 - r2 * r2, 0.0, 1.0);
      let lampColor = wgColorFlux[li].rgb * (window * window / (distSq + 0.01));
      if (!any(lampColor > vec3f(0.0))) { continue; }
      let delta = pr.xyz - origin;
      let reachSq = dot(delta, delta);
      let invReach = inverseSqrt(max(reachSq, 1e-6));
      if (!occluded(grid, origin, delta * invReach, reachSq * invReach)) {
        light += lampColor * nl;
      }
    }
  }
  let generalCount = select(extraTotal, locals, overflow);
  for (var li = 0u; li < generalCount; li++) {
    let source = scene_lights[select(wgExtraIds[li], li, overflow)];
    if (source.colorIntensity.w <= 0.0) { continue; }
    let offset = source.posRange.xyz - world;
    let distSq = dot(offset, offset);
    let range = source.posRange.w;
    let rangeSq = range * range;
    let safeSq = max(distSq, 1e-4);
    if (safeSq >= rangeSq) { continue; }
    let rawDot = dot(offset, n);
    if (rawDot <= 0.0) { continue; }
    let invDist = inverseSqrt(safeSq);
    let toward = offset * invDist;
    let nl = rawDot * invDist;
    let kind = source.outerKindShadowLayers.y;
    var cone = 1.0;
    var softness = 0.01;
    if (kind == 1u) {
      cone = smoothstep(bitcast<f32>(source.outerKindShadowLayers.x), source.dirInner.w, dot(-toward, source.dirInner.xyz));
    } else if (kind >= 2u) {
      let q = source.dirInner;
      let face = vec3f(0.0, 0.0, 1.0);
      let cosine = dot(-toward, face + 2.0 * cross(q.xyz, cross(q.xyz, face) + q.w * face));
      cone = select(4.0 * max(0.0, cosine), 2.0 * abs(cosine), kind == 3u);
      let halfSize = vec2f(bitcast<f32>(source.outerKindShadowLayers.x), bitcast<f32>(source.outerKindShadowLayers.z));
      softness = max(softness, dot(halfSize, halfSize) / 3.0);
    }
    if (cone <= 0.0) { continue; }
    let r2 = safeSq / rangeSq;
    let window = clamp(1.0 - r2 * r2, 0.0, 1.0);
    let lampColor = source.colorIntensity.rgb * (source.colorIntensity.w / (4.0 * 3.14159265359))
      * (window * window / (distSq + softness)) * cone;
    if (!any(lampColor > vec3f(0.0))) { continue; }
    let delta = source.posRange.xyz - origin;
    let reachSq = dot(delta, delta);
    let invReach = inverseSqrt(max(reachSq, 1e-6));
    if (!occluded(grid, origin, delta * invReach, reachSq * invReach)) {
      light += lampColor * nl;
    }
  }
  return color * light / 3.14159265;
}

@compute @workgroup_size(256) fn relight(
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
  let gSize = vec3i(dims.xyz);
  let rawCells = u32(gSize.x * gSize.y * gSize.z);
  let bSize = (vec3u(gSize) + vec3u(3u)) >> vec3u(2u);
  let firstCell = u32(dims.w);
  let grid = Grid(gSize, firstCell, firstCell + rawCells, volume.centerFirst.xyz,
    probes.span * 0.5 / max(extent.x, max(extent.y, extent.z)), bSize);
  let i = probe - u32(volume.centerFirst.w);
  let n = vec3u(volume.countsGain.xyz);
  let q = vec3f(f32(i % n.x), f32((i / n.x) % n.y), f32(i / (n.x * n.y)));
  let point = grid.center + (2.0 * (q + 0.5) / volume.countsGain.xyz - 1.0) * extent;
  if (lane == 0u) {
    displacement = relocate(grid, point, extent / volume.countsGain.xyz);
    atomicStore(&wgPointCount, 0u);
    atomicStore(&wgExtraCount, 0u);
    atomicStore(&wgOverflow, 0u);
  }
  workgroupBarrier();
  let locals = u32(scene_frame.renderParams.w);
  let halfGrid = vec3f(grid.size) * (0.5 / grid.scale);
  for (var l = lane; l < locals; l += 256u) {
    let s = scene_lights[l];
    let r = s.posRange.w;
    if (s.colorIntensity.w > 0.0 && r > 0.0) {
      let d = max(abs(s.posRange.xyz - grid.center) - halfGrid, vec3f(0.0));
      if (dot(d, d) < r * r) {
        if (s.outerKindShadowLayers.y == 0u) {
          let slot = atomicAdd(&wgPointCount, 1u);
          if (slot < 32u) {
            wgPosRange[slot] = s.posRange;
            wgColorFlux[slot] = vec4f(s.colorIntensity.rgb * (s.colorIntensity.w / (4.0 * 3.14159265359)), 0.0);
          } else {
            let ex = atomicAdd(&wgExtraCount, 1u);
            if (ex < 32u) { wgExtraIds[ex] = l; } else { atomicStore(&wgOverflow, 1u); }
          }
        } else {
          let ex = atomicAdd(&wgExtraCount, 1u);
          if (ex < 32u) { wgExtraIds[ex] = l; } else { atomicStore(&wgOverflow, 1u); }
        }
      }
    }
  }
  workgroupBarrier();
  let overflow = atomicLoad(&wgOverflow) != 0u;
  let pointTotal = min(atomicLoad(&wgPointCount), 32u);
  let extraTotal = min(atomicLoad(&wgExtraCount), 32u);
  let center = point + displacement;
  // assign 4x8 octahedral tiles per 32-lane simdgroup for coherent ray traversal
  let sg = lane >> 5u;
  let sl = lane & 31u;
  let rx = (sl & 3u) | ((sg & 3u) << 2u);
  let ry = ((sl >> 2u) & 7u) | ((sg >> 2u) << 3u);
  let rIdx = rx + ry * 16u;
  let uv = (vec2f(f32(rx), f32(ry)) + 0.5) * 0.125 - 1.0;
  let d = probeRay(uv);
  let hit = trace(grid, center, d, 200.0);
  let jacobian = dot(abs(d), vec3f(1.0));
  let weight = jacobian * jacobian * jacobian / 64.0;
  // integrate sky visibility with the same directional basis as the indirect light.
  var incident = vec3f(0.0);
  var light = vec4f(0.0, 0.0, 0.0, weight / 3.14159265);
  if (hit.surface != 0u) {
    incident = min(radiance(grid, center, d, hit, pointTotal, extraTotal, overflow, locals), vec3f(64512.0));
    light = vec4f(incident * weight, 0.0);
  } else if (scene_frame.displayParams.y > 0.0) {
    light = vec4f(daylight(d) * weight, light.a);
  }
  // visibility moments are relative to the unchanged interpolation lattice.
  let dist = select(hit.distance, clamp(hit.distance + dot(displacement, d), 0.001, 199.875), hit.surface != 0u);
  probeLight[probe].rays[rIdx] = vec2u(pack2x16float(incident.rg), pack2x16float(vec2f(incident.b, dist)));
  wgRayLight[rIdx] = light;
  workgroupBarrier();
  if (lane < 144u) {
    let k = lane >> 4u;
    let chunk = lane & 15u;
    var acc = vec4f(0.0);
    let base = chunk * 16u;
    for (var r = 0u; r < 16u; r++) {
      let idx = base + r;
      let dir = probeRay((vec2f(f32(idx & 15u), f32(idx >> 4u)) + 0.5) * 0.125 - 1.0);
      acc += wgRayLight[idx] * shBasis(k, dir);
    }
    wgPart[lane] = acc;
  }
  workgroupBarrier();
  if (lane < 9u) {
    var sum = vec4f(0.0);
    let base = lane * 16u;
    for (var p = 0u; p < 16u; p++) { sum += wgPart[base + p]; }
    probeLight[probe].coefficients[lane] = sum;
  }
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

@compute @workgroup_size(16, 16) fn resolveLight(
  @builtin(workgroup_id) group: vec3u, @builtin(local_invocation_id) at: vec3u) {
  let probe = u32(probes.first) + group.x;
  let tile = probeTile(probe);
  if (at.x < 8u && at.y < 8u) {
    let n = tileRay(at.xy, 8u);
    let c = probeLight[probe].coefficients;
    let lux = 3.141593 * 0.282095 * c[0]
      + 2.094395 * 0.488603 * (n.y * c[1] + n.z * c[2] + n.x * c[3])
      + 0.785398 * (1.092548 * (n.x * n.y * c[4] + n.y * n.z * c[5] + n.x * n.z * c[7])
        + 0.315392 * (3.0 * n.z * n.z - 1.0) * c[6] + 0.546274 * (n.x * n.x - n.y * n.y) * c[8]);
    textureStore(resolved, tile * 8u + at.xy, vec4f(clamp(lux.rgb, vec3f(0.0), vec3f(64512.0)), saturate(lux.a)));
  }
  let pixel = at.xy;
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
`

// rasterize along each axis without a depth test so overlapping surfaces
// survive. an atomic cell keeps a single coherent material and normal.
const survey = (earlyBounds: boolean) => /* wgsl */ `
struct Capture {
  centerScale: vec4f,
  sizeAxis: vec4f,
}
@group(3) @binding(0) var<uniform> capture: Capture;
@group(3) @binding(1) var<storage, read_write> voxels: array<atomic<u32>>;

fn deposit(in: VertexOut, lit: bool) -> u32 {
  let size = capture.sizeAxis.xyz;
  let pos = (in.world - capture.centerScale.xyz) * capture.centerScale.w + size * 0.5;
  ${earlyBounds ? 'if (any(pos < vec3f(0.0)) || any(pos >= size)) { return 0u; }' : ''}
  let screen = in.clip.xy / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, normalize(in.normal), normalize(eyePosition() - in.world), screen);
  if (alphaMask && surf.color.a < matUniform.emissive.w) { return 0u; }
  ${earlyBounds ? '' : 'if (any(pos < vec3f(0.0)) || any(pos >= size)) { return 0u; }'}
  let cell = vec3u(pos);
  let index = cell.x + u32(size.x) * (cell.y + u32(size.y) * cell.z);
  let glow = select(surf.color.rgb, surf.emissive + surf.color.rgb * in.emissive, lit);
  let peak = max(glow.r, max(glow.g, glow.b));
  var light = surf.color.rgb * (1.0 - surf.metalness) * surf.occlusion;
  var power = 0u;
  if (peak >= 0.005) {
    light = glow / peak;
    power = u32(clamp(round(log2(peak) * 4.0 + 32.0), 1.0, 63.0));
  }
  let rgb = vec3u(round(sqrt(saturate(light)) * 31.0));
  let n = surf.normal;
  let p = n.xy / max(1e-6, dot(abs(n), vec3f(1.0)));
  let folded = (1.0 - abs(p.yx)) * select(vec2f(-1.0), vec2f(1.0), p >= vec2f(0.0));
  let oct = vec2u(round((select(folded, p, n.z >= 0.0) + 1.0) * 15.5));
  let word = rgb.r | (rgb.g << 5u) | (rgb.b << 10u) | (oct.x << 15u) | (oct.y << 20u)
    | (power << 25u) | 0x80000000u;
  if (atomicLoad(&voxels[index]) < word) {
    if (atomicMax(&voxels[index], word) == 0u) {
      let uSize = vec3u(size);
      let bSize = (uSize + vec3u(3u)) >> vec3u(2u);
      let bIdx = (cell.x >> 2u) + bSize.x * ((cell.y >> 2u) + bSize.y * (cell.z >> 2u));
      let bit = (cell.x & 3u) | ((cell.y & 3u) << 2u) | ((cell.z & 1u) << 4u);
      let rawCells = uSize.x * uSize.y * uSize.z;
      atomicOr(&voxels[rawCells + bIdx * 2u + ((cell.z & 2u) >> 1u)], 1u << bit);
    }
  }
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
