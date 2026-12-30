import { cachedPostPipeline, hdrFormat } from './post'
import { unrollLoops } from './unrollLoops'

export const ssrWGSL = /* wgsl */ `
struct SsrFrame {
  prevViewProj: mat4x4f,
  prevForward: vec4f, // xyz = previous camera forward, w = previous orthoHeight
  prevEye: vec4f,     // xyz = previous camera eye, w = hasHistory (0 or 1)
  params: vec4f,      // intensity, maxDistance, thickness, maxRoughness
  limits: vec4f,      // steps, maxMip, 0, 0
  region: vec4f,      // uv minX, minY, sizeX, sizeY
}
// @group(3) bindings 0..1 are reserved for LightProbes voxel survey capture
@group(3) @binding(2) var ssrColor: texture_2d<f32>;
@group(3) @binding(3) var ssrDepth: texture_2d<f32>;
@group(3) @binding(4) var ssrSampler: sampler;
@group(3) @binding(5) var<uniform> ssrFrame: SsrFrame;

fn ssrIgn(pixel: vec2f) -> f32 {
  return fract(52.9829189 * fract(dot(pixel, vec2f(0.06711056, 0.00583715))));
}

// carry homogeneous screen coordinates and linear eye depth along the ray.
fn ssrProject(point: vec4f) -> vec4f {
  let clip = ssrFrame.prevViewProj * point;
  let depth = dot(point.xyz - point.w * ssrFrame.prevEye.xyz, ssrFrame.prevForward.xyz);
  return vec4f(clip.xy * vec2f(0.5, -0.5) + 0.5 * clip.w, depth, clip.w);
}

struct SsrHit {
  uv: vec2f,
  dist: f32,
  towardCam: f32,
}

fn traceSsrHit(world: vec3f, reflDir: vec3f, normal: vec3f, view: vec3f, roughness: f32, pixel: vec2f) -> SsrHit {
  let maxRough = ssrFrame.params.w;
  if (ssrFrame.prevEye.w <= 0.0 || ssrFrame.params.x <= 0.0 || roughness >= maxRough) {
    return SsrHit(vec2f(0.0), -1.0, 0.0);
  }
  let towardCam = dot(reflDir, view);
  if (towardCam > 0.85) { return SsrHit(vec2f(0.0), -1.0, 0.0); }
  let steps = u32(clamp(ssrFrame.limits.x, 4.0, 32.0));
  let maxDist = ssrFrame.params.y;
  let baseThickness = ssrFrame.params.z;
  let start = ssrProject(vec4f(world + normal * 0.018, 1.0));
  let ray = ssrProject(vec4f(reflDir, 0.0));
  if (start.w <= 0.001 || any(start.xy < vec2f(0.0)) || any(start.xy > vec2f(start.w))) {
    return SsrHit(vec2f(0.0), -1.0, 0.0);
  }
  // a narrow specular lobe cannot hide a full step of noise.
  let jitter = 0.625 + (ssrIgn(floor(pixel)) - 0.5) * min(0.75, 4.0 * roughness * roughness);
  let step = 1.0 / f32(steps);
  let distScale = maxDist * step * step;
  let firstDist = distScale * jitter * jitter;
  let loN = start.xy - 0.001 * start.w;
  let loD = ray.xy - 0.001 * ray.w;
  let hiN = 0.999 * start.w - start.xy;
  let hiD = 0.999 * ray.w - ray.xy;
  if (
    start.w + ray.w * firstDist <= 0.001 ||
    any(loN + loD * firstDist <= vec2f(0.0)) ||
    any(hiN + hiD * firstDist <= vec2f(0.0))
  ) {
    return SsrHit(vec2f(0.0), -1.0, 0.0);
  }
  // all five screen/near bounds are linear in dist, so clip once before marching.
  var maxRayDist = maxDist + 1.0;
  if (ray.w < 0.0) { maxRayDist = min(maxRayDist, (0.001 - start.w) / ray.w); }
  if (loD.x < 0.0) { maxRayDist = min(maxRayDist, -loN.x / loD.x); }
  if (loD.y < 0.0) { maxRayDist = min(maxRayDist, -loN.y / loD.y); }
  if (hiD.x < 0.0) { maxRayDist = min(maxRayDist, -hiN.x / hiD.x); }
  if (hiD.y < 0.0) { maxRayDist = min(maxRayDist, -hiN.y / hiD.y); }
  let startReg = start.xy * ssrFrame.region.zw + start.w * ssrFrame.region.xy;
  let rayReg = ray.xy * ssrFrame.region.zw + ray.w * ssrFrame.region.xy;
  let startZ = start.z;
  let startW = start.w;
  let rayZ = ray.z;
  let rayW = ray.w;
  let posRayZ = max(0.0, rayZ);
  let isOrtho = ssrFrame.prevForward.w > 0.0;
  var prevDist = 0.0;
  var previous = vec2f(0.0);
  var hitDist = -1.0;
  var hit = vec2f(0.0);

  for (var i = 0u; i < steps; i++) {
    let t = f32(i) + jitter;
    let dist = distScale * t * t;
    if (dist >= maxRayDist) { break; }
    let pw = startW + rayW * dist;
    let pz = startZ + rayZ * dist;
    let sceneDepth = textureSampleLevel(ssrDepth, ssrSampler, (startReg + rayReg * dist) / pw, 0.0).r;
    let diff = pz - sceneDepth;
    let slab = baseThickness + dist * 0.045;
    let current = vec2f(diff, select(sceneDepth, 1.0, isOrtho));
    if (sceneDepth > 0.0 && diff > 0.0 && (previous.x < 0.0 || diff < slab + (dist - prevDist) * posRayZ)) {
      var lo = prevDist;
      var hi = dist;
      var front = previous;
      var back = current;
      for (var b = 0u; b < 3u; b++) {
        // on a plane the depth error is linear in ray distance after division
        // by scene depth in perspective, or directly in orthographic views.
        let a = -front.x * back.y;
        let weight = select(0.5, a / max(a + back.x * front.y, 1e-7), a > 0.0);
        let mid = mix(lo, hi, weight);
        let mpw = startW + rayW * mid;
        let mpz = startZ + rayZ * mid;
        let mDepth = textureSampleLevel(ssrDepth, ssrSampler, (startReg + rayReg * mid) / mpw, 0.0).r;
        let sample = vec2f(mpz - mDepth, select(mDepth, 1.0, isOrtho));
        if (mDepth > 0.0 && sample.x >= -0.001 * mDepth) {
          hi = mid;
          back = sample;
          if (sample.x <= 0.001 * mDepth) { break; }
        } else {
          lo = mid;
          front = sample;
        }
      }
      // a near hit cannot borrow the full scene thickness. that would turn
      // a narrow silhouette into a wall behind the reflection origin.
      let thickness = min(slab, hi * 0.25);
      if (abs(back.x) < thickness) {
        // filtered depth can put a surface between two disjoint silhouettes.
        let hitUv = (startReg + rayReg * hi) / (startW + rayW * hi);
        let nearest = textureLoad(ssrDepth, vec2i(hitUv * vec2f(textureDimensions(ssrDepth))), 0).r;
        if (nearest > 0.0 && abs(nearest - (startZ + hi * rayZ)) < 1.25 * thickness) {
          hitDist = hi;
          hit = (hitUv - ssrFrame.region.xy) / ssrFrame.region.zw;
        }
        break;
      }
    }
    previous = current;
    prevDist = dist;
  }

  return SsrHit(hit, hitDist, towardCam);
}

fn shadeSsrHit(hit: SsrHit, roughness: f32) -> vec4f {
  let maxRough = ssrFrame.params.w;
  if (hit.dist < 0.0 || roughness >= maxRough) { return vec4f(0.0); }
  let maxDist = ssrFrame.params.y;
  let hitUv = ssrFrame.region.xy + hit.uv * ssrFrame.region.zw;
  let edge = min(hit.uv, 1.0 - hit.uv);
  let edgeFade = smoothstep(0.0, 0.09, min(edge.x, edge.y));
  let distFade = 1.0 - smoothstep(maxDist * 0.65, maxDist, hit.dist);
  let roughFade = 1.0 - smoothstep(maxRough * 0.6, maxRough, roughness);
  let camFade = 1.0 - smoothstep(0.55, 0.85, hit.towardCam);
  let mip = clamp(roughness * (0.9 + hit.dist * 0.14) * ssrFrame.limits.y, 0.0, ssrFrame.limits.y);
  let color = textureSampleLevel(ssrColor, ssrSampler, hitUv, mip).rgb;
  let alpha = clamp(edgeFade * distFade * roughFade * camFade * ssrFrame.params.x, 0.0, 1.0);
  return vec4f(color, alpha);
}

fn traceSsr(world: vec3f, reflDir: vec3f, normal: vec3f, view: vec3f, roughness: f32, pixel: vec2f) -> vec4f {
  return shadeSsrHit(traceSsrHit(world, reflDir, normal, view, roughness, pixel), roughness);
}
`

export type SsrGpu = Awaited<ReturnType<typeof ssrGpu>>

// opaque pipeline keys include layout identity. only the history belongs to a camera.
const readLayouts = new WeakMap<GPUDevice, GPUBindGroupLayout>()

function reflectionLayout(device: GPUDevice) {
  const existing = readLayouts.get(device)
  if (existing) return existing
  const layout = device.createBindGroupLayout({
    label: 'ssr:read',
    entries: [
      {
        binding: 2,
        visibility: GPUShaderStage.FRAGMENT,
        texture: { sampleType: 'float' },
      },
      {
        binding: 3,
        visibility: GPUShaderStage.FRAGMENT,
        texture: { sampleType: 'float' },
      },
      {
        binding: 4,
        visibility: GPUShaderStage.FRAGMENT,
        sampler: { type: 'filtering' },
      },
      {
        binding: 5,
        visibility: GPUShaderStage.FRAGMENT,
        buffer: { type: 'uniform' },
      },
    ],
  })

  readLayouts.set(device, layout)
  return layout
}

export async function ssrGpu(
  device: GPUDevice,
  count: number,
  format: GPUTextureFormat = hdrFormat,
) {
  const readLayout = reflectionLayout(device)
  const captureCode = unrollLoops(/* wgsl */ `
struct CaptureUniform {
  viewport: vec4f,
  xy: vec4f,
  z: vec4f,
  lens: vec4f, // orthoHeight, 0, 0, 0
}
@group(0) @binding(0) var sourceColor: texture_2d<f32>;
@group(0) @binding(1) var sourceDepth: texture_depth_${count > 1 ? 'multisampled_' : ''}2d;
@group(0) @binding(2) var<uniform> cap: CaptureUniform;

@vertex fn fullscreen(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let corner = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(corner * 2.0 - 1.0, 0.0, 1.0);
}

fn linearDepth(pixel: vec2i) -> f32 {
  let z = textureLoad(sourceDepth, pixel, 0);
  if (z >= 1.0) { return 0.0; }
  if (cap.lens.x > 0.0) { return (cap.z.w - z) / cap.z.z; }
  let ndc = ((vec2f(pixel) + 0.5 - cap.viewport.xy) / cap.viewport.zw) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let xy = (ndc + cap.xy.zw) / cap.xy.xy;
  return cap.z.w / min(-0.000001, z + cap.z.z - dot(cap.z.xy, xy));
}

struct CaptureOut {
  @location(0) color: vec4f,
  @location(1) depth: vec4f,
}

@fragment fn capture(@builtin(position) pos: vec4f) -> CaptureOut {
  let lo = vec2i(cap.viewport.xy);
  let hi = lo + vec2i(cap.viewport.zw) - 1;
  let base = vec2i(floor(pos.xy) * 2.0);
  let p00 = clamp(base, lo, hi);
  let p10 = clamp(base + vec2i(1, 0), lo, hi);
  let p01 = clamp(base + vec2i(0, 1), lo, hi);
  let p11 = clamp(base + vec2i(1, 1), lo, hi);
  let c = 0.25 * (
    textureLoad(sourceColor, p00, 0).rgb +
    textureLoad(sourceColor, p10, 0).rgb +
    textureLoad(sourceColor, p01, 0).rgb +
    textureLoad(sourceColor, p11, 0).rgb
  );
  let d = linearDepth(p00);
  return CaptureOut(vec4f(c, 1.0), vec4f(d, 0.0, 0.0, 1.0));
}
`)

  const mipCode = /* wgsl */ `
@group(0) @binding(0) var srcTex: texture_2d<f32>;
@group(0) @binding(1) var srcSampler: sampler;

struct Screen {
  @builtin(position) pos: vec4f,
  @location(0) uv: vec2f,
}
@vertex fn fullscreen(@builtin(vertex_index) index: u32) -> Screen {
  let p = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return Screen(vec4f(p * 2.0 - 1.0, 0.0, 1.0), vec2f(p.x, 1.0 - p.y));
}

@fragment fn blurMip(in: Screen) -> @location(0) vec4f {
  let t = 1.0 / vec2f(textureDimensions(srcTex));
  let a = textureSampleLevel(srcTex, srcSampler, in.uv + vec2f(-0.75, -0.75) * t, 0.0).rgb;
  let b = textureSampleLevel(srcTex, srcSampler, in.uv + vec2f( 0.75, -0.75) * t, 0.0).rgb;
  let c = textureSampleLevel(srcTex, srcSampler, in.uv + vec2f(-0.75,  0.75) * t, 0.0).rgb;
  let d = textureSampleLevel(srcTex, srcSampler, in.uv + vec2f( 0.75,  0.75) * t, 0.0).rgb;
  return vec4f(0.25 * (a + b + c + d), 1.0);
}
`

  const [capture, mip] = await Promise.all([
    cachedPostPipeline(device, `ssr-capture/${count}/${format}`, () => {
      const module = device.createShaderModule({
        label: 'ssr:capture',
        code: captureCode,
      })
      return {
        layout: 'auto',
        multisample: { count: 1 },
        vertex: { module, entryPoint: 'fullscreen' },
        fragment: {
          module,
          entryPoint: 'capture',
          targets: [{ format }, { format: 'r16float' }],
        },
      }
    }),
    cachedPostPipeline(device, `ssr-mip/${format}`, () => {
      const module = device.createShaderModule({
        label: 'ssr:mip',
        code: mipCode,
      })
      return {
        layout: 'auto',
        multisample: { count: 1 },
        vertex: { module, entryPoint: 'fullscreen' },
        fragment: {
          module,
          entryPoint: 'blurMip',
          targets: [{ format }],
        },
      }
    }),
  ])

  const sampler = device.createSampler({
    magFilter: 'linear',
    minFilter: 'linear',
    mipmapFilter: 'linear',
    addressModeU: 'clamp-to-edge',
    addressModeV: 'clamp-to-edge',
  })
  const emptyColor = device.createTexture({
    label: 'ssr:empty-color',
    size: [1, 1],
    format,
    usage: GPUTextureUsage.TEXTURE_BINDING,
  })
  const emptyDepth = device.createTexture({
    label: 'ssr:empty-depth',
    size: [1, 1],
    format: 'r16float',
    usage: GPUTextureUsage.TEXTURE_BINDING,
  })
  const emptyUniform = device.createBuffer({
    size: 144,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  })
  const emptyGroup = device.createBindGroup({
    layout: readLayout,
    entries: [
      { binding: 2, resource: emptyColor.createView() },
      { binding: 3, resource: emptyDepth.createView() },
      { binding: 4, resource: sampler },
      { binding: 5, resource: { buffer: emptyUniform } },
    ],
  })
  const frameUniform = device.createBuffer({
    size: 144,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  })
  const captureUniform = device.createBuffer({
    size: 64,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  })

  return {
    layout: readLayout,
    capture,
    mip,
    sampler,
    emptyGroup,
    frameUniform,
    captureUniform,
    dispose() {
      emptyColor.destroy()
      emptyDepth.destroy()
      emptyUniform.destroy()
      frameUniform.destroy()
      captureUniform.destroy()
    },
  }
}
