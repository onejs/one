import { hdrFormat } from './post'
import { viewPointWGSL } from './screenDepth'

export async function volumetricFogGpu(
  device: GPUDevice,
  count: number,
  sharedCode: string,
  scene: GPUBindGroupLayout,
  shadows: GPUBindGroupLayout,
  format: GPUTextureFormat = hdrFormat,
) {
  const module = device.createShaderModule({
    label: 'scene volumetric fog',
    code:
      sharedCode +
      /* wgsl */ `
struct FogFrame {
  xy: vec4f,
  z: vec4f,
  medium: vec3f,
}
@group(3) @binding(0) var fogDepth: texture_depth_${count > 1 ? 'multisampled_' : ''}2d;
@group(3) @binding(1) var<uniform> fog: FogFrame;

${viewPointWGSL}

fn phase(cosine: f32, g: f32) -> f32 {
  let g2 = g * g;
  let d = max(0.0001, 1.0 + g2 - 2.0 * g * cosine);
  return (1.0 - g2) / (4.0 * PI * d * sqrt(d));
}

fn scatter(pixel: vec4f, point: vec3f, ray: vec3f, g: f32, dir0Phase: f32) -> vec3f {
  var lightAt = frame.ambient.rgb * frame.ambient.w / (4.0 * PI);
  let dirCount = u32(frame.renderParams.z);
  for (var i = 0u; i < dirCount; i++) {
    let sun = frame.dirLights[i];
    var visibility = 1.0;
    var p = dir0Phase;
    if (i == 0u) {
      visibility = sampleDirectionalShadow(point, vec3f(0.0));
    } else {
      p = phase(dot(ray, sun.dirIlluminance.xyz), g);
    }
    lightAt += sun.colorAngular.rgb * (sun.dirIlluminance.w * visibility * p);
  }
  if (frame.renderParams.w <= 0.0) { return lightAt; }
  let cluster = clusterIndexFor(pixel, point);
  let base = cluster * u32(frame.clusterParams.z);
  let count = clusterCounts[cluster];
  for (var i = 0u; i < count; i++) {
    let light = lights[clusterIndices[base + i]];
    let toLight = light.posRange.xyz - point;
    let distSq = dot(toLight, toLight);
    let range = light.posRange.w;
    let rangeSq = range * range;
    if (distSq >= rangeSq) { continue; }
    let invDist = inverseSqrt(max(distSq, 1e-10));
    let towardLight = toLight * invDist;
    let kind = light.outerKindShadowLayers.y;
    var cone = 1.0;
    var softRadiusSq = 0.01;
    if (kind == 1u) {
      let outerCos = bitcast<f32>(light.outerKindShadowLayers.x);
      let cosAngle = dot(-towardLight, light.dirInner.xyz);
      if (cosAngle <= outerCos) { continue; }
      cone = smoothstep(outerCos, light.dirInner.w, cosAngle);
    } else if (kind >= 2u) {
      let cosine = dot(-towardLight, rotate(light.dirInner, vec3f(0.0, 0.0, 1.0)));
      cone = select(4.0 * max(0.0, cosine), 2.0 * abs(cosine), kind == 3u);
      let halfSize = vec2f(bitcast<f32>(light.outerKindShadowLayers.x), bitcast<f32>(light.outerKindShadowLayers.z));
      softRadiusSq = max(softRadiusSq, dot(halfSize, halfSize) / 3.0);
    }
    if (cone <= 0.0) { continue; }
    var visibility = 1.0;
    let slot = light.outerKindShadowLayers.z;
    if (slot > 0u && kind < 2u) {
      let tile = select(slot - 1u + cubeFaceIndex(-towardLight), slot - 1u, kind == 1u);
      visibility = sampleAtlasShadow(tile, point, vec3f(0.0));
    }
    let r2 = distSq / rangeSq;
    let window = max(0.0, 1.0 - r2 * r2);
    let flux = light.colorIntensity.rgb * light.colorIntensity.w;
    lightAt += flux * (window * window * cone * visibility * phase(dot(ray, towardLight), g)
      / (4.0 * PI * (distSq + softRadiusSq)));
  }
  return lightAt;
}

@fragment fn integrateFog(@builtin(position) pixel: vec4f) -> @location(0) vec4f {
  let viewport = vec2f(frame.clusterParams.w, frame.viewportParams.x);
  let ndc = ((pixel.xy - frame.viewportOrigin) / viewport) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ortho = frame.atlasParams.z > 0.0;
  let depth = textureLoad(fogDepth, vec2i(pixel.xy), 0);
  let view = viewPoint(ndc, depth, fog.xy, fog.z, ortho);
  let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
  let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
  let forward = -vec3f(frame.view[0].z, frame.view[1].z, frame.view[2].z);
  let xy = right * view.x + up * view.y;
  let offset = forward * view.z;
  let origin = frame.camera.xyz + select(vec3f(0.0), xy, ortho);
  let segment = offset + select(xy, vec3f(0.0), ortho);
  let distance = length(segment);
  let ray = segment / max(distance, 0.00001);

  let density = fog.medium.x;
  let g = fog.medium.y;
  let dir0Phase = select(0.0, phase(dot(ray, frame.dirLights[0].dirIlluminance.xyz), g), u32(frame.renderParams.z) > 0u);
  let limit = min(distance, 6.0 / density);
  let steps = u32(fog.medium.z);
  var previous = 0.0;
  var transmit = 1.0;
  var scattering = vec3f(0.0);
  for (var i = 0u; i < steps; i++) {
    let t = f32(i + 1u) / f32(steps);
    let end = limit * t * t;
    let next = exp(-density * end);
    let point = origin + (0.5 * (previous + end)) * ray;
    scattering += (transmit - next) * scatter(pixel, point, ray, g, dir0Phase);
    previous = end;
    transmit = next;
  }
  return vec4f(scattering, exp(-density * distance));
}
`,
  })
  const input = device.createBindGroupLayout({
    entries: [
      {
        binding: 0,
        visibility: GPUShaderStage.FRAGMENT,
        texture: { sampleType: 'depth', multisampled: count > 1 },
      },
      { binding: 1, visibility: GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } },
    ],
  })
  const pipeline = await device.createRenderPipelineAsync({
    layout: device.createPipelineLayout({
      bindGroupLayouts: [
        scene,
        device.createBindGroupLayout({ entries: [] }),
        shadows,
        input,
      ],
    }),
    multisample: { count: 1 },
    vertex: { module, entryPoint: 'depthClearVertex' },
    fragment: {
      module,
      entryPoint: 'integrateFog',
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
  })
  return {
    pipeline,
    uniform: device.createBuffer({
      size: 48,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    }),
    resolved: true,
  }
}
