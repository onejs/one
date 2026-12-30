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

fn point(pixel: vec2f) -> vec3f {
  let lower = camera.viewport.xy;
  let size = camera.viewport.zw;
  let at = clamp(floor(pixel), lower, lower + size - 1.0);
  let z = textureLoad(depth, vec2i(at), 0);
  let ndc = ((at + 0.5 - lower) / size) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let xy = (ndc + camera.xy.zw) / camera.xy.xy;
  if (camera.forward.w > 0.0) { return vec3f(xy, (camera.z.w - z) / camera.z.z); }
  let d = camera.z.w / min(-0.000001, z + camera.z.z - dot(camera.z.xy, xy));
  return vec3f(xy * d, d);
}

fn viewNormal(pixel: vec2f, center: vec3f) -> vec3f {
  let dx = point(pixel + vec2f(1.0, 0.0)) - center;
  let mx = center - point(pixel - vec2f(1.0, 0.0));
  let dy = point(pixel + vec2f(0.0, 1.0)) - center;
  let my = center - point(pixel - vec2f(0.0, 1.0));
  let crossAxis = cross(select(dx, mx, abs(mx.z) < abs(dx.z)), select(dy, my, abs(my.z) < abs(dy.z)));
  let unit = crossAxis * inverseSqrt(max(dot(crossAxis, crossAxis), 1e-15));
  // a floor under a lens that looks up leans away from the lens axis and still faces the eye.
  let facing = select(dot(unit, center), unit.z, camera.forward.w > 0.0);
  return select(-unit, unit, facing < 0.0);
}
`

  const halfCode = unrollLoops(/* wgsl */ `
${shared}

fn horizonArc(h1: f32, h2: f32, gamma: f32, cosN: f32) -> f32 {
  let sinN = sin(gamma);
  let a1 = 0.25 * (-cos(2.0 * h1 - gamma) + cosN + 2.0 * h1 * sinN);
  let a2 = 0.25 * (-cos(2.0 * h2 + gamma) + cosN - 2.0 * h2 * sinN);
  let unoccluded = max(cosN + gamma * sinN, 0.05);
  return clamp((a1 + a2) / unoccluded, 0.0, 1.0);
}

// half-res Jimenez GTAO: 2 IGN-rotated slices x 3 steps per side with thickness falloff
// so foreground objects do not project dark halos onto distant backgrounds.
@fragment fn traceHalf(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let lower = camera.viewport.xy;
  let size = camera.viewport.zw;
  let fullPixel = clamp(floor(position.xy) * 2.0 + 0.5, lower, lower + size - 1.0);
  if (textureLoad(depth, vec2i(fullPixel), 0) >= 1.0) { return vec4f(1.0, 0.0, 0.0, 1.0); }
  let center = point(fullPixel);
  let normal = viewNormal(fullPixel, center);
  let viewDir = select(normalize(-center), vec3f(0.0, 0.0, -1.0), camera.forward.w > 0.0);
  let radius = camera.right.w;
  let projection = radius * size.y * camera.xy.y * 0.5;
  let pixels = min(96.0, projection / select(max(center.z, 0.001), 1.0, camera.forward.w > 0.0));
  if (pixels < 1.5) { return vec4f(1.0, center.z, 0.0, 1.0); }

  let noise = ign(floor(position.xy));
  let stepNoise = fract(noise * 7.231);
  let invRadius = 1.0 / max(radius, 0.001);
  var visibility = 0.0;
  var weightSum = 0.0;

  for (var s = 0u; s < 2u; s++) {
    let phi = (noise + f32(s) * 0.5) * PI;
    let dir = vec2f(cos(phi), sin(phi));
    let orthoDir = vec3f(dir.x, -dir.y, 0.0);
    let planeCross = cross(orthoDir, viewDir);
    let planeN = planeCross * inverseSqrt(max(dot(planeCross, planeCross), 1e-12));
    let projNormal = normal - planeN * dot(normal, planeN);
    let projLen = length(projNormal);
    if (projLen < 1e-4) { continue; }
    let sliceTangent = cross(viewDir, planeN);
    let cosN = clamp(dot(projNormal, viewDir) / projLen, -1.0, 1.0);
    let gamma = select(-1.0, 1.0, dot(projNormal, sliceTangent) >= 0.0) * acos(cosN);

    let maxH1 = clamp(gamma + HALF_PI, 0.0, PI);
    let maxH2 = clamp(HALF_PI - gamma, 0.0, PI);
    var h1 = maxH1;
    var h2 = maxH2;

    for (var i = 0u; i < 3u; i++) {
      let t = (f32(i) + 0.35 + 0.55 * stepNoise) / 3.0;
      let offset = dir * max(1.5, t * t * pixels);

      let d1 = point(fullPixel + offset) - center;
      let len1 = length(d1);
      if (len1 > 1e-4 && len1 < radius * 1.65) {
        let falloff = clamp(1.0 - max(0.0, len1 * invRadius - 0.55) / 1.1, 0.0, 1.0);
        let theta = acos(clamp(dot(d1 / len1, viewDir), -1.0, 1.0));
        let candidate = mix(maxH1, theta + 0.035, falloff * falloff);
        h1 = min(h1, candidate);
      }

      let d2 = point(fullPixel - offset) - center;
      let len2 = length(d2);
      if (len2 > 1e-4 && len2 < radius * 1.65) {
        let falloff = clamp(1.0 - max(0.0, len2 * invRadius - 0.55) / 1.1, 0.0, 1.0);
        let theta = acos(clamp(dot(d2 / len2, viewDir), -1.0, 1.0));
        let candidate = mix(maxH2, theta + 0.035, falloff * falloff);
        h2 = min(h2, candidate);
      }
    }

    visibility += projLen * horizonArc(h1, h2, gamma, cosN);
    weightSum += projLen;
  }

  let vis = select(1.0, visibility / weightSum, weightSum > 1e-4);
  return vec4f(vis, center.z, 0.0, 1.0);
}
`)

  const fullCode = unrollLoops(/* wgsl */ `
${shared}
@group(0) @binding(2) var aoHalf: texture_2d<f32>;

${fogWGSL}

// trace only the gap between the receiver and its shadow map bias. depth
// samples have to clear both the light ray and the local tangent plane.
fn contact(pixel: vec2f, center: vec3f, normal: vec3f, pixels: f32) -> f32 {
  let sun = camera.sun;
  if (sun.w <= 0.0 || pixels < 3.0) { return 0.0; }
  let light = vec3f(dot(sun.xyz, camera.right.xyz), dot(sun.xyz, camera.up.xyz), dot(sun.xyz, camera.forward.xyz));
  let cosine = dot(light, normal);
  if (cosine <= 0.02) { return 0.0; }
  let scale = select(max(center.z, 0.001), 1.0, camera.forward.w > 0.0);
  let dz = select(light.z / scale, 0.0, camera.forward.w > 0.0);
  let density = camera.xy.xy * camera.viewport.zw * 0.5 / scale;
  let projected = (light.xy - center.xy * dz) * density * vec2f(1.0, -1.0);
  let pixelSize = 1.0 / density.y;
  let reach = min(camera.right.w * 0.38, min(pixelSize * 24.0, 14.0 / max(0.01, length(projected))));
  let bias = pixelSize * 0.44;
  let jitter = (ign(floor(pixel)) - 0.5) * 0.45;
  var shade = 0.0;
  for (var i = 1u; i <= 6u; i++) {
    let t = clamp((f32(i) + jitter) / 6.0, 0.08, 1.0);
    let step = reach * t * (0.52 + 0.48 * t);
    let w = 1.0 + dz * step;
    let at = pixel + projected * (step / max(w, 0.01));
    if (w > 0.01 && all(at >= camera.viewport.xy) && all(at < camera.viewport.xy + camera.viewport.zw)) {
      let delta = point(at) - center;
      let gap = step * light.z - delta.z;
      let hit = smoothstep(bias, 2.5 * bias, min(gap, dot(normal, delta)))
        * (1.0 - smoothstep(4.0 * pixelSize + step, 8.0 * pixelSize + 1.6 * step, gap));
      shade = max(shade, hit * (1.0 - 0.7 * t * t));
    }
  }
  return sun.w * shade * smoothstep(0.02, 0.32, cosine) * smoothstep(3.0, 12.0, pixels);
}

@fragment fn shade(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = position.xy;
  if (textureLoad(depth, vec2i(pixel), 0) >= 1.0) { return vec4f(0.0, 0.0, 0.0, 1.0); }
  let center = point(pixel);
  let normal = viewNormal(pixel, center);

  // 3x3 depth-aware bilateral upsample from the half-res GTAO target
  let halfMin = vec2i(floor(camera.viewport.xy * 0.5));
  let halfMax = min(vec2i(textureDimensions(aoHalf)) - 1, vec2i(ceil((camera.viewport.xy + camera.viewport.zw) * 0.5)) - 1);
  let halfCenter = vec2i(floor(pixel * 0.5));
  let depthSigma = max(0.055 * center.z, 0.035);
  var visSum = 0.0;
  var wSum = 0.0;
  for (var dy = -1; dy <= 1; dy++) {
    for (var dx = -1; dx <= 1; dx++) {
      let at = clamp(halfCenter + vec2i(dx, dy), halfMin, halfMax);
      let tap = textureLoad(aoHalf, at, 0);
      if (tap.g <= 0.0) { continue; }
      let spatial = select(select(0.45, 0.72, dx == 0 || dy == 0), 1.0, dx == 0 && dy == 0);
      let dz = abs(tap.g - center.z) / depthSigma;
      let w = spatial * exp(-dz * dz);
      visSum += tap.r * w;
      wSum += w;
    }
  }
  let rawVis = select(1.0, visSum / wSum, wSum > 1e-4);
  // multi-bounce visibility lift keeps deep crevices rich instead of crushed black mud
  let multiVis = rawVis / max(1.0 - 0.32 * (1.0 - rawVis), 0.35);
  let baseAmbient = clamp((1.0 - multiVis) * camera.up.w, 0.0, 0.92);

  // reduce ambient darkening on surfaces directly facing the sun so sunlit areas stay vivid
  var directRelief = 1.0;
  if (camera.sun.w > 0.0) {
    let light = vec3f(dot(camera.sun.xyz, camera.right.xyz), dot(camera.sun.xyz, camera.up.xyz), dot(camera.sun.xyz, camera.forward.xyz));
    let sunFacing = smoothstep(0.05, 0.55, dot(light, normal));
    let sunShare = clamp(camera.sun.w / 0.62, 0.0, 1.0);
    directRelief = mix(1.0, 0.45, sunFacing * sunShare);
  }
  let ambient = baseAmbient * directRelief;

  let radius = camera.right.w;
  let projection = radius * camera.viewport.w * camera.xy.y * 0.5;
  let pixels = min(96.0, projection / select(max(center.z, 0.001), 1.0, camera.forward.w > 0.0));
  let sunContact = contact(pixel, center, normal, pixels);
  let occlusion = clamp(1.0 - (1.0 - ambient) * (1.0 - sunContact), 0.0, 0.92);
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
