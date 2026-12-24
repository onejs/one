import { fogWGSL } from './fog'
import { cachedPostPipeline, hdrFormat } from './post'
import { unrollLoops } from './unrollLoops'

export async function ambientOcclusionGpu(
  device: GPUDevice,
  count: number,
  format: GPUTextureFormat = hdrFormat,
) {
  const pipeline = await cachedPostPipeline(device, `ao/${count}/${format}`, () => {
    const module = device.createShaderModule({
      label: 'scene ambient occlusion',
      code: unrollLoops(/* wgsl */ `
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
}
@group(0) @binding(0) var depth: texture_depth_${count > 1 ? 'multisampled_' : ''}2d;
@group(0) @binding(1) var<uniform> camera: Camera;

${fogWGSL}

@vertex fn fullscreen(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let corner = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(corner * 2.0 - 1.0, 0.0, 1.0);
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

@fragment fn shade(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = position.xy;
  if (textureLoad(depth, vec2i(pixel), 0) >= 1.0) { return vec4f(0.0, 0.0, 0.0, 1.0); }
  let center = point(pixel);
  let dx = point(pixel + vec2f(1.0, 0.0)) - center;
  let mx = center - point(pixel - vec2f(1.0, 0.0));
  let dy = point(pixel + vec2f(0.0, 1.0)) - center;
  let my = center - point(pixel - vec2f(0.0, 1.0));
  let crossAxis = cross(select(dx, mx, abs(mx.z) < abs(dx.z)), select(dy, my, abs(my.z) < abs(dy.z)));
  let unit = crossAxis * inverseSqrt(max(dot(crossAxis, crossAxis), 1e-15));
  let normal = select(-unit, unit, unit.z < 0.0);
  let radius = camera.right.w;
  let projection = radius * camera.viewport.w * camera.xy.y * 0.5;
  let pixels = min(96.0, projection / select(max(center.z, 0.001), 1.0, camera.forward.w > 0.0));
  var shade = 0.0;
  for (var i = 0u; i < 12u; i++) {
    let angle = f32(i) * 2.39996323;
    let step = sqrt((f32(i) + 1.0) / 12.0) * pixels;
    let delta = point(pixel + vec2f(cos(angle), sin(angle)) * step) - center;
    let distance = length(delta);
    let angleToNormal = dot(delta, normal) / max(distance, 0.0001);
    shade += max(0.0, angleToNormal - 0.04) * max(0.0, 1.0 - distance / radius);
  }
  let occlusion = clamp(shade * (camera.up.w / 12.0), 0.0, 0.95);
  let ray = camera.right.xyz * center.x + camera.up.xyz * center.y + camera.forward.xyz * center.z;
  let mist = fogAmount(ray, camera.eye.xyz, camera.fogColor.w, camera.fog, camera.eye.w);
  return vec4f(camera.fogColor.rgb * mist * occlusion, 1.0 - occlusion);
}
`),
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
  })
  const uniform = device.createBuffer({
    size: 144,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  })
  return { pipeline, uniform, resolved: true }
}
