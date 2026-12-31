import { fogWGSL } from './fog'
import { cachedPostPipeline, hdrFormat } from './post'
import { unrollLoops } from './unrollLoops'

export async function ambientOcclusionGpu(
  device: GPUDevice,
  count: number,
  format: GPUTextureFormat = hdrFormat,
) {
  const shared = /* wgsl */ `
struct Camera {
  viewport: vec4f,
  xy: vec4f,
  z: vec4f,
  eye: vec4f,
  right: vec4f,
  up: vec4f,
  forward: vec4f,
  fogColor: vec4f,
  fog: vec4f,
  sun: vec4f,
}
@group(0) @binding(0) var depth: texture_depth_${count > 1 ? 'multisampled_' : ''}2d;
@group(0) @binding(1) var<uniform> camera: Camera;

const PI: f32 = 3.14159265359;
const HALF_PI: f32 = 1.57079632679;

@vertex fn fullscreen(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let corner = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(corner * 2.0 - 1.0, 0.0, 1.0);
}

fn ign(pixel: vec2f) -> f32 {
  return fract(52.9829189 * fract(dot(pixel, vec2f(0.06711056, 0.00583715))));
}

struct RayBasis {
  lower: vec2f,
  hi: vec2f,
  iLo: vec2i,
  iHi: vec2i,
  scale: vec2f,
  bias: vec2f,
  ortho: bool,
  oblique: bool,
}

fn makeRayBasis() -> RayBasis {
  let lower = camera.viewport.xy;
  let size = camera.viewport.zw;
  let hi = lower + size - 1.0;
  let scale = vec2f(2.0, -2.0) / (size * camera.xy.xy);
  let bias = (((0.5 - lower) / size) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0) + camera.xy.zw) / camera.xy.xy;
  return RayBasis(lower, hi, vec2i(lower), vec2i(hi), scale, bias, camera.forward.w > 0.0, camera.z.x != 0.0 || camera.z.y != 0.0);
}

fn depthZ(at: vec2f, z: f32, basis: RayBasis) -> f32 {
  if (basis.ortho) { return (camera.z.w - z) / camera.z.z; }
  if (!basis.oblique) { return camera.z.w / min(-0.000001, z + camera.z.z); }
  let xy = at * basis.scale + basis.bias;
  return camera.z.w / min(-0.000001, z + camera.z.z - dot(camera.z.xy, xy));
}

fn pointFromDepth(at: vec2f, z: f32, basis: RayBasis) -> vec3f {
  let xy = at * basis.scale + basis.bias;
  if (basis.ortho) { return vec3f(xy, (camera.z.w - z) / camera.z.z); }
  let d = select(
    camera.z.w / min(-0.000001, z + camera.z.z - dot(camera.z.xy, xy)),
    camera.z.w / min(-0.000001, z + camera.z.z),
    !basis.oblique,
  );
  return vec3f(xy * d, d);
}

fn viewNormalAt(iAt: vec2i, center: vec3f, cXY: vec2f, basis: RayBasis) -> vec3f {
  let xp = vec2i(min(iAt.x + 1, basis.iHi.x), iAt.y);
  let xm = vec2i(max(iAt.x - 1, basis.iLo.x), iAt.y);
  let yp = vec2i(iAt.x, min(iAt.y + 1, basis.iHi.y));
  let ym = vec2i(iAt.x, max(iAt.y - 1, basis.iLo.y));
  let zxp = textureLoad(depth, xp, 0);
  let zxm = textureLoad(depth, xm, 0);
  let zyp = textureLoad(depth, yp, 0);
  let zym = textureLoad(depth, ym, 0);
  var dzxp: f32;
  var dzxm: f32;
  var dzyp: f32;
  var dzym: f32;
  if (!basis.ortho && !basis.oblique) {
    let zw = camera.z.w;
    let zz = camera.z.z;
    dzxp = zw / min(-0.000001, zxp + zz);
    dzxm = zw / min(-0.000001, zxm + zz);
    dzyp = zw / min(-0.000001, zyp + zz);
    dzym = zw / min(-0.000001, zym + zz);
  } else {
    dzxp = depthZ(vec2f(xp), zxp, basis);
    dzxm = depthZ(vec2f(xm), zxm, basis);
    dzyp = depthZ(vec2f(yp), zyp, basis);
    dzym = depthZ(vec2f(ym), zym, basis);
  }
  let useMx = abs(center.z - dzxm) < abs(dzxp - center.z);
  let useMy = abs(center.z - dzym) < abs(dzyp - center.z);
  let xD = select(dzxp, dzxm, useMx);
  let yD = select(dzyp, dzym, useMy);
  let dzx = select(xD - center.z, center.z - xD, useMx);
  let dzy = select(yD - center.z, center.z - yD, useMy);
  // cross(vx, vy) simplifies algebraically because quadratic cXY*dzx*dzy terms cancel identically.
  let a = basis.scale.x * select(xD, 1.0, basis.ortho);
  let b = basis.scale.y * select(yD, 1.0, basis.ortho);
  let crossAxis = vec3f(
    -b * dzx,
    -a * dzy,
    a * b + select(a * cXY.y * dzy + b * cXY.x * dzx, 0.0, basis.ortho),
  );
  let unit = crossAxis * inverseSqrt(max(dot(crossAxis, crossAxis), 1e-15));
  // a floor under a lens that looks up leans away from the lens axis and still faces the eye.
  let facing = select(dot(unit, center), unit.z, basis.ortho);
  return select(-unit, unit, facing < 0.0);
}
`

  const halfCode = unrollLoops(/* wgsl */ `
${shared}

fn horizonArc(h1: f32, h2: f32, gamma: f32, cosN: f32, sinN: f32) -> f32 {
  let sum = 2.0 * cosN + 2.0 * (h1 - h2) * sinN - cos(2.0 * h1 - gamma) - cos(2.0 * h2 + gamma);
  let unoccluded = max(cosN + gamma * sinN, 0.05);
  return clamp((0.25 * sum) / unoccluded, 0.0, 1.0);
}

// half-res Jimenez GTAO: 2 tile-rotated slices x 3 steps per side with thickness falloff
// so foreground objects do not project dark halos onto distant backgrounds. depth holds front
// faces only, so distance toward the eye counts three times.
@fragment fn traceHalf(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let basis = makeRayBasis();
  let fullPixel = clamp(floor(position.xy) * 2.0 + 0.5, basis.lower, basis.hi);
  let centerAt = floor(fullPixel);
  let iAt = vec2i(centerAt);
  let z0 = textureLoad(depth, iAt, 0);
  if (z0 >= 1.0) { return vec4f(1.0, 0.0, 0.0, 1.0); }
  let cXY = centerAt * basis.scale + basis.bias;
  let cD = depthZ(centerAt, z0, basis);
  let center = vec3f(select(cXY * cD, cXY, basis.ortho), cD);
  let normal = viewNormalAt(iAt, center, cXY, basis);
  let viewDir = select(normalize(-center), vec3f(0.0, 0.0, -1.0), basis.ortho);
  let radius = camera.right.w;
  let projection = radius * camera.viewport.w * camera.xy.y * 0.5;
  let pixels = min(96.0, projection / select(max(center.z, 0.001), 1.0, basis.ortho));
  if (pixels < 1.5) { return vec4f(1.0, center.z, 0.0, 1.0); }

  // the upsample averages 3x3 taps, so nine fixed directions a tile leave no grain behind.
  let cell = vec2u(position.xy) % 3u;
  let noise = (f32(cell.x + 3u * ((cell.x + cell.y) % 3u)) + 0.5) / 18.0;
  let stepNoise = (f32(cell.y + 3u * ((cell.x + 2u * cell.y) % 3u)) + 0.5) / 9.0;
  let invSpan = 1.0 / (max(radius, 0.001) * 1.1);
  let maxDist = radius * 1.65;
  let maxDistSq = maxDist * maxDist;
  let phi0 = noise * PI;
  let dir0 = vec2f(cos(phi0), sin(phi0));
  var visibility = 0.0;
  var weightSum = 0.0;

  for (var s = 0u; s < 2u; s++) {
    let dir = select(vec2f(-dir0.y, dir0.x), dir0, s == 0u);
    let orthoDir = vec3f(dir.x, -dir.y, 0.0);
    let planeCross = cross(orthoDir, viewDir);
    let planeN = planeCross * inverseSqrt(max(dot(planeCross, planeCross), 1e-12));
    let projNormal = normal - planeN * dot(normal, planeN);
    let projLen = length(projNormal);
    if (projLen >= 1e-4) {
      let sliceTangent = cross(viewDir, planeN);
      let cosN = clamp(dot(projNormal, viewDir) / projLen, -1.0, 1.0);
      let signG = select(-1.0, 1.0, dot(projNormal, sliceTangent) >= 0.0);
      let gamma = signG * acos(cosN);
      let sinN = signG * sqrt(max(0.0, 1.0 - cosN * cosN));

      let rawH1 = gamma + HALF_PI;
      let rawH2 = HALF_PI - gamma;
      let maxH1 = clamp(rawH1, 0.0, PI);
      let maxH2 = clamp(rawH2, 0.0, PI);
      var h1 = maxH1;
      var h2 = maxH2;
      // cos(gamma + pi/2 - 0.035) = cosN*sin(0.035) - sinN*cos(0.035) avoids 4 cos() calls per pixel.
      var cosLim1 = select(
        2.0,
        select(-0.99938756, cosN * 0.03499285 - sinN * 0.99938756, rawH1 < PI) - 1e-5,
        h1 > 0.035,
      );
      var cosLim2 = select(
        2.0,
        select(-0.99938756, sinN * 0.99938756 + cosN * 0.03499285, rawH2 < PI) - 1e-5,
        h2 > 0.035,
      );

      for (var i = 0u; i < 3u; i++) {
        let t = (f32(i) + 0.35 + 0.55 * stepNoise) / 3.0;
        let offset = dir * max(1.5, t * t * pixels);

        let at1 = clamp(floor(fullPixel + offset), basis.lower, basis.hi);
        let at2 = clamp(floor(fullPixel - offset), basis.lower, basis.hi);
        let z1 = textureLoad(depth, vec2i(at1), 0);
        let z2 = textureLoad(depth, vec2i(at2), 0);
        if (z1 < 1.0) {
          let d1 = pointFromDepth(at1, z1, basis) - center;
          let sq1 = dot(d1, d1);
          if (sq1 > 1e-8 && sq1 < maxDistSq) {
            let inv1 = inverseSqrt(sq1);
            let along1 = dot(d1, viewDir);
            let cosTheta1 = clamp(along1 * inv1, -1.0, 1.0);
            if (cosTheta1 > cosLim1) {
              let nearer = max(along1, 0.0);
              let falloff = clamp(1.5 - sqrt(sq1 + 8.0 * nearer * nearer) * invSpan, 0.0, 1.0);
              let candidate = mix(maxH1, acos(cosTheta1) + 0.035, falloff * falloff);
              if (candidate < h1) {
                h1 = candidate;
                cosLim1 = select(2.0, cos(h1 - 0.035) - 1e-5, h1 > 0.035);
              }
            }
          }
        }

        if (z2 < 1.0) {
          let d2 = pointFromDepth(at2, z2, basis) - center;
          let sq2 = dot(d2, d2);
          if (sq2 > 1e-8 && sq2 < maxDistSq) {
            let inv2 = inverseSqrt(sq2);
            let along2 = dot(d2, viewDir);
            let cosTheta2 = clamp(along2 * inv2, -1.0, 1.0);
            if (cosTheta2 > cosLim2) {
              let nearer = max(along2, 0.0);
              let falloff = clamp(1.5 - sqrt(sq2 + 8.0 * nearer * nearer) * invSpan, 0.0, 1.0);
              let candidate = mix(maxH2, acos(cosTheta2) + 0.035, falloff * falloff);
              if (candidate < h2) {
                h2 = candidate;
                cosLim2 = select(2.0, cos(h2 - 0.035) - 1e-5, h2 > 0.035);
              }
            }
          }
        }
      }

      visibility += projLen * horizonArc(h1, h2, gamma, cosN, sinN);
      weightSum += projLen;
    }
  }

  let vis = select(1.0, visibility / weightSum, weightSum > 1e-4);
  return vec4f(vis, center.z, 0.0, 1.0);
}
`)

  const fullCode = unrollLoops(/* wgsl */ `
${shared}
@group(0) @binding(2) var aoHalf: texture_2d<f32>;

${fogWGSL}

fn contactStepPersp(
  ip: vec2i, z: f32, step: f32, t: f32, center: vec3f, normal: vec3f, lightZ: f32,
  pixelSize: f32, bias: f32, basis: RayBasis,
) -> f32 {
  if (z >= 1.0) { return 0.0; }
  // zDen < 0, so multiplying by zDen flips both inequalities and rejects misses without dividing.
  let zDen = min(-0.000001, z + camera.z.z);
  let rayZ = center.z + step * lightZ;
  let maxGap = 8.0 * pixelSize + 1.6 * step;
  if (camera.z.w <= (rayZ - bias) * zDen || camera.z.w >= (rayZ - maxGap) * zDen) { return 0.0; }
  let sampleZ = camera.z.w / zDen;
  let dzSample = sampleZ - center.z;
  let gap = rayZ - sampleZ;
  let xy = vec2f(ip) * basis.scale + basis.bias;
  let delta = vec3f(xy * sampleZ - center.xy, dzSample);
  let hit = smoothstep(bias, 2.5 * bias, min(gap, dot(normal, delta)))
    * (1.0 - smoothstep(4.0 * pixelSize + step, maxGap, gap));
  return hit * (1.0 - 0.7 * t * t);
}

// trace only the gap between the receiver and its shadow map bias. depth
// samples have to clear both the light ray and the local tangent plane.
fn contact(pixel: vec2f, center: vec3f, normal: vec3f, light: vec3f, cosine: f32, pixels: f32, basis: RayBasis) -> f32 {
  let sun = camera.sun;
  let scale = select(max(center.z, 0.001), 1.0, basis.ortho);
  let dz = select(light.z / scale, 0.0, basis.ortho);
  let density = camera.xy.xy * camera.viewport.zw * 0.5 / scale;
  let projected = (light.xy - center.xy * dz) * density * vec2f(1.0, -1.0);
  let pixelSize = 1.0 / density.y;
  let reach = min(camera.right.w * 0.38, min(pixelSize * 24.0, 14.0 / max(0.01, length(projected))));
  let bias = pixelSize * 0.44;
  let jitter = (ign(floor(pixel)) - 0.5) * 0.45;
  let upper = basis.lower + camera.viewport.zw;
  var shade = 0.0;
  let t1 = (1.0 + jitter) * (1.0 / 6.0);
  let t2 = (2.0 + jitter) * (1.0 / 6.0);
  let t3 = (3.0 + jitter) * (1.0 / 6.0);
  let t4 = (4.0 + jitter) * (1.0 / 6.0);
  let t5 = (5.0 + jitter) * (1.0 / 6.0);
  let t6 = min((6.0 + jitter) * (1.0 / 6.0), 1.0);
  let s6 = reach * t6 * (0.52 + 0.48 * t6);
  let w6 = 1.0 + dz * s6;
  let at6 = pixel + projected * (s6 / max(w6, 0.01));
  // step/(1 + dz*step) is monotone when w6 > 0.01, so an in-bounds endpoint guarantees every earlier step is too.
  if (!basis.ortho && !basis.oblique && w6 > 0.01 && all(at6 >= basis.lower) && all(at6 < upper)) {
    let s1 = reach * t1 * (0.52 + 0.48 * t1);
    let s2 = reach * t2 * (0.52 + 0.48 * t2);
    let s3 = reach * t3 * (0.52 + 0.48 * t3);
    let ip1 = vec2i(pixel + projected * (s1 / (1.0 + dz * s1)));
    let ip2 = vec2i(pixel + projected * (s2 / (1.0 + dz * s2)));
    let ip3 = vec2i(pixel + projected * (s3 / (1.0 + dz * s3)));
    let z1 = textureLoad(depth, ip1, 0);
    let z2 = textureLoad(depth, ip2, 0);
    let z3 = textureLoad(depth, ip3, 0);
    shade = max(shade, contactStepPersp(ip1, z1, s1, t1, center, normal, light.z, pixelSize, bias, basis));
    shade = max(shade, contactStepPersp(ip2, z2, s2, t2, center, normal, light.z, pixelSize, bias, basis));
    shade = max(shade, contactStepPersp(ip3, z3, s3, t3, center, normal, light.z, pixelSize, bias, basis));
    if (shade < 1.0 - 0.7 * t4 * t4) {
      let s4 = reach * t4 * (0.52 + 0.48 * t4);
      let s5 = reach * t5 * (0.52 + 0.48 * t5);
      let ip4 = vec2i(pixel + projected * (s4 / (1.0 + dz * s4)));
      let ip5 = vec2i(pixel + projected * (s5 / (1.0 + dz * s5)));
      let ip6 = vec2i(at6);
      let z4 = textureLoad(depth, ip4, 0);
      let z5 = textureLoad(depth, ip5, 0);
      let z6 = textureLoad(depth, ip6, 0);
      shade = max(shade, contactStepPersp(ip4, z4, s4, t4, center, normal, light.z, pixelSize, bias, basis));
      shade = max(shade, contactStepPersp(ip5, z5, s5, t5, center, normal, light.z, pixelSize, bias, basis));
      shade = max(shade, contactStepPersp(ip6, z6, s6, t6, center, normal, light.z, pixelSize, bias, basis));
    }
  } else {
    for (var i = 1u; i <= 6u; i++) {
      let t = min((f32(i) + jitter) * (1.0 / 6.0), 1.0);
      let cap = 1.0 - 0.7 * t * t;
      if (shade >= cap) { break; }
      let step = reach * t * (0.52 + 0.48 * t);
      let w = 1.0 + dz * step;
      let at = pixel + projected * (step / max(w, 0.01));
      if (w <= 0.01 || any(at < basis.lower) || any(at >= upper)) { break; }
      let ip = vec2i(at);
      let z = textureLoad(depth, ip, 0);
      if (z < 1.0) {
        let sampleZ = depthZ(vec2f(ip), z, basis);
        let dzSample = sampleZ - center.z;
        let gap = step * light.z - dzSample;
        let maxGap = 8.0 * pixelSize + 1.6 * step;
        if (gap > bias && gap < maxGap) {
          let xy = vec2f(ip) * basis.scale + basis.bias;
          let sampleXY = select(xy * sampleZ, xy, basis.ortho);
          let delta = vec3f(sampleXY - center.xy, dzSample);
          let hit = smoothstep(bias, 2.5 * bias, min(gap, dot(normal, delta)))
            * (1.0 - smoothstep(4.0 * pixelSize + step, maxGap, gap));
          shade = max(shade, hit * cap);
        }
      }
    }
  }
  return sun.w * shade * smoothstep(0.02, 0.32, cosine) * smoothstep(3.0, 12.0, pixels);
}

@fragment fn shade(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = position.xy;
  let basis = makeRayBasis();
  let centerAt = clamp(floor(pixel), basis.lower, basis.hi);
  let iAt = vec2i(centerAt);
  let z0 = textureLoad(depth, iAt, 0);
  if (z0 >= 1.0) { discard; }
  let cXY = centerAt * basis.scale + basis.bias;
  let cD = depthZ(centerAt, z0, basis);
  let center = vec3f(select(cXY * cD, cXY, basis.ortho), cD);

  // 3x3 depth-aware bilateral upsample from the half-res GTAO target (no continue so unrollLoops unrolls both loops)
  let halfMin = vec2i(floor(basis.lower * 0.5));
  let halfMax = min(vec2i(textureDimensions(aoHalf)) - 1, vec2i(ceil((basis.lower + camera.viewport.zw) * 0.5)) - 1);
  let halfCenter = vec2i(floor(pixel * 0.5));
  let hx = vec3i(
    max(halfCenter.x - 1, halfMin.x),
    clamp(halfCenter.x, halfMin.x, halfMax.x),
    min(halfCenter.x + 1, halfMax.x),
  );
  let hy = vec3i(
    max(halfCenter.y - 1, halfMin.y),
    clamp(halfCenter.y, halfMin.y, halfMax.y),
    min(halfCenter.y + 1, halfMax.y),
  );
  let depthSigma = max(0.055 * center.z, 0.035);
  let negInvSigmaSqLog2 = -1.44269504 / (depthSigma * depthSigma);
  var visSum = 0.0;
  var wSum = 0.0;
  for (var dy = 0; dy < 3; dy++) {
    let ty = hy[dy];
    let t0 = textureLoad(aoHalf, vec2i(hx.x, ty), 0);
    let t1 = textureLoad(aoHalf, vec2i(hx.y, ty), 0);
    let t2 = textureLoad(aoHalf, vec2i(hx.z, ty), 0);
    let sSide = select(0.45, 0.72, dy == 1);
    let sMid = select(0.72, 1.0, dy == 1);
    if (t0.g > 0.0) {
      let dz = t0.g - center.z;
      let w = sSide * exp2(dz * dz * negInvSigmaSqLog2);
      visSum += t0.r * w;
      wSum += w;
    }
    if (t1.g > 0.0) {
      let dz = t1.g - center.z;
      let w = sMid * exp2(dz * dz * negInvSigmaSqLog2);
      visSum += t1.r * w;
      wSum += w;
    }
    if (t2.g > 0.0) {
      let dz = t2.g - center.z;
      let w = sSide * exp2(dz * dz * negInvSigmaSqLog2);
      visSum += t2.r * w;
      wSum += w;
    }
  }
  let rawVis = select(1.0, visSum / wSum, wSum > 1e-4);
  // multi-bounce visibility lift keeps deep crevices rich instead of crushed black mud
  let multiVis = rawVis / max(1.0 - 0.32 * (1.0 - rawVis), 0.35);
  let baseAmbient = clamp((1.0 - multiVis) * camera.up.w, 0.0, 0.92);

  let radius = camera.right.w;
  let projection = radius * camera.viewport.w * camera.xy.y * 0.5;
  let pixels = min(96.0, projection / select(max(center.z, 0.001), 1.0, basis.ortho));

  // skip the 4-tap normal reconstruction when no sun relief or contact shadow can fire
  var ambient = baseAmbient;
  var sunContact = 0.0;
  if (camera.sun.w > 0.0 && (baseAmbient > 0.001 || pixels >= 3.0)) {
    let normal = viewNormalAt(iAt, center, cXY, basis);
    let light = vec3f(dot(camera.sun.xyz, camera.right.xyz), dot(camera.sun.xyz, camera.up.xyz), dot(camera.sun.xyz, camera.forward.xyz));
    let cosine = dot(light, normal);
    if (baseAmbient > 0.001) {
      let sunFacing = smoothstep(0.05, 0.55, cosine);
      let sunShare = clamp(camera.sun.w / 0.62, 0.0, 1.0);
      ambient = baseAmbient * mix(1.0, 0.45, sunFacing * sunShare);
    }
    if (pixels >= 3.0 && cosine > 0.02) {
      sunContact = contact(pixel, center, normal, light, cosine, pixels, basis);
    }
  }

  let occlusion = clamp(1.0 - (1.0 - ambient) * (1.0 - sunContact), 0.0, 0.92);
  if (occlusion <= 0.0) { discard; }
  let ray = camera.right.xyz * center.x + camera.up.xyz * center.y + camera.forward.xyz * center.z;
  let mist = fogAmount(ray, camera.eye.xyz, camera.fogColor.w, camera.fog, camera.eye.w);
  return vec4f(camera.fogColor.rgb * mist * occlusion, 1.0 - occlusion);
}
`)

  const [halfPipeline, pipeline] = await Promise.all([
    cachedPostPipeline(device, `ao-half/${count}`, () => {
      const module = device.createShaderModule({
        label: 'scene ambient occlusion half',
        code: halfCode,
      })
      return {
        layout: 'auto',
        multisample: { count: 1 },
        vertex: { module, entryPoint: 'fullscreen' },
        fragment: {
          module,
          entryPoint: 'traceHalf',
          targets: [{ format: 'rg16float' }],
        },
      }
    }),
    cachedPostPipeline(device, `ao/${count}/${format}`, () => {
      const module = device.createShaderModule({
        label: 'scene ambient occlusion',
        code: fullCode,
      })
      return {
        layout: 'auto',
        multisample: { count: 1 },
        vertex: { module, entryPoint: 'fullscreen' },
        fragment: {
          module,
          entryPoint: 'shade',
          targets: [
            {
              format,
              blend: {
                color: { srcFactor: 'one', dstFactor: 'src-alpha' },
                alpha: { srcFactor: 'zero', dstFactor: 'one' },
              },
            },
          ],
        },
      }
    }),
  ])
  const uniform = device.createBuffer({
    size: 160,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  })
  return { pipeline, halfPipeline, uniform, resolved: true }
}
