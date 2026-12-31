import { recordOf } from '../assets'
import { cachedPostPipeline } from './post'
import type { TextureUploads } from './textureGpu'

const scatteringWGSL = /* wgsl */ `
fn atmosphere(ray: vec3f) -> vec3f {
  let radius = environment.mie.z;
  let height = environment.mie.w;
  let eye = vec3f(frame.camera.x, max(0.0, frame.camera.y) + radius, frame.camera.z);
  let r2 = dot(eye, eye);
  let b = dot(eye, ray);
  let top = radius + height;
  let groundHit = radius * radius - r2 + b * b;
  let hitsGround = groundHit > 0.0 && b < 0.0;
  let exit = -b + sqrt(max(0.0, top * top - r2 + b * b));
  let travel = min(exit, select(exit, -b - sqrt(max(groundHit, 0.0)), hitsGround));
  let dl = frame.dirLights[0];
  let hasSun = frame.renderParams.z > 0.0;
  let sun = select(normalize(vec3f(.35, .75, .24)), dl.dirIlluminance.xyz, hasSun);
  let tint = select(vec3f(1.0), dl.colorAngular.rgb, hasSun);
  let exposure = select(1.0, dl.dirIlluminance.w / 27000.0, hasSun);
  let mu = dot(ray, sun);
  let g = environment.mie.y;
  let g2 = g * g;
  let phaseR = 0.0596831 * (1.0 + mu * mu);
  let denom = max(.001, 1.0 + g2 - 2.0 * g * mu);
  let phaseM = 0.0795775 * (1.0 - g2) / (denom * sqrt(denom));
  let betaR = environment.rayleigh.rgb;
  let betaM = vec3f(environment.mie.x);
  let betaO = environment.ozone.rgb;
  let step = max(0.0, travel) * 0.125;
  let invHeight = 1.0 / height;
  let sunR = betaR * (height * .1);
  let sunM = betaM * (height * .015);
  let sunO = betaO * (height * .14);
  let scatR = betaR * phaseR;
  let scatM = betaM * phaseM;
  let rayStep = ray * step;
  var p = eye + rayStep * 0.5;
  var extinction = vec3f(0.0);
  var scatter = vec3f(0.0);
  for (var i = 0u; i < 8u; i++) {
    let p2 = dot(p, p);
    let invP = inverseSqrt(p2);
    let hNorm = max(0.0, p2 * invP - radius) * invHeight;
    let rayleigh = exp(hNorm * -10.0);
    let mie = exp(hNorm * (-1.0 / .015));
    let ozone = exp(-abs(hNorm - .3) * 7.0);
    extinction += (betaR * rayleigh + betaM * mie + betaO * ozone) * step;
    let sunAngle = dot(p, sun) * invP;
    if (sunAngle > -.10) {
      let airMass = 1.0 / max(.095, sunAngle);
      let optical = extinction + (sunR * rayleigh + sunM * mie + sunO * ozone) * airMass;
      let day = smoothstep(-.10, .035, sunAngle);
      scatter += exp(-optical) * (scatR * rayleigh + scatM * mie) * day;
    }
    p += rayStep;
  }
  var total = scatter * (17.0 * step);
  if (hitsGround) {
    total += environment.ground.rgb * exp(-extinction) * max(0.05, dot(normalize(eye), sun));
  }
  return max(vec3f(0.0), total * tint * exposure);
}
`

export const environmentSkyWGSL = (air: boolean, skybox = true) => /* wgsl */ `
struct ProbeRegion {
  centerGain: vec4f,
  extentBlend: vec4f,
  levels: vec4f,
}

struct EnvironmentFrame {
  skybox: vec4f,
  rayleigh: vec4f,
  mie: vec4f,
  ozone: vec4f,
  ground: vec4f,
  probes: array<ProbeRegion, 4>,
}

${air ? scatteringWGSL : ''}

${
  air || skybox
    ? `fn environmentSky(ray: vec3f, background: vec3f, spread: f32) -> vec3f {
  var rgb = background;
  let sky = environment.skybox;
  ${air ? 'if (sky.w < 1.0 && environment.rayleigh.w > 0.0) { rgb = mix(rgb, atmosphere(ray), environment.rayleigh.w); }' : ''}
  ${
    skybox
      ? `if (sky.w > 0.0) {
    let d = vec3f(sky.x * ray.x - sky.y * ray.z, ray.y, sky.y * ray.x + sky.x * ray.z);
    let lod = clamp(spread / 1.3, 0.0, 1.0) * f32(textureNumLevels(skyFaces) - 1u);
    rgb = mix(rgb, textureSampleLevel(skyFaces, environmentSampler, d, lod).rgb * sky.z, sky.w);
  }`
      : ''
  }
  return rgb;
}`
    : ''
}

`

const reflectionWGSL = /* wgsl */ `
fn probeCoordinates(d: vec3f) -> vec3f {
  let a = abs(d);
  var face: f32;
  var xy: vec2f;
  if (a.x >= max(a.y, a.z)) {
    face = select(1.0, 0.0, d.x > 0.0);
    xy = vec2f(select(-d.z, d.z, d.x > 0.0), -d.y) / max(1e-5, a.x);
  } else if (a.y >= a.z) {
    face = select(3.0, 2.0, d.y > 0.0);
    xy = vec2f(-d.x, select(-d.z, d.z, d.y > 0.0)) / max(1e-5, a.y);
  } else {
    face = select(5.0, 4.0, d.z > 0.0);
    xy = vec2f(select(d.x, -d.x, d.z > 0.0), -d.y) / max(1e-5, a.z);
  }
  return vec3f(xy * 0.5 + 0.5, face);
}

fn probeLight(world: vec3f, ray: vec3f, spread: f32) -> vec4f {
  var sampled = vec3f(0.0);
  var total = 0.0;
  for (var i = 0u; i < 4u; i++) {
    let probe = environment.probes[i];
    if (probe.centerGain.w <= 0.0) { continue; }
    let position = world - probe.centerGain.xyz;
    let extent = probe.extentBlend.xyz;
    let over = max(abs(position) - extent, vec3f(0.0));
    let overSq = dot(over, over);
    let blend = max(.0001, probe.extentBlend.w);
    if (overSq >= blend * blend) { continue; }
    let fade = select(smoothstep(0.0, blend, sqrt(overSq)), 0.0, overSq <= 0.0);
    let weight = 1.0 - fade;
    if (weight <= 0.0) { continue; }
    let reciprocal = select(vec3f(-1.0), vec3f(1.0), ray >= vec3f(0.0)) / max(abs(ray), vec3f(1e-5));
    let edge = (select(-extent, extent, ray >= vec3f(0.0)) - position) * reciprocal;
    let direction = position + ray * min(edge.x, min(edge.y, edge.z));
    let coords = probeCoordinates(direction);
    let lod = probe.levels.x + clamp(spread / 1.3, 0.0, 1.0) * probe.levels.y;
    sampled += textureSampleLevel(probeFaces, environmentSampler, coords.xy, i32(i * 6u) + i32(coords.z), lod).rgb
      * probe.centerGain.w * probe.levels.z * weight;
    total += weight;
  }
  return vec4f(sampled / max(1e-5, total), min(1.0, total));
}
`

const environmentWGSL = (
  air: boolean,
  reflections: boolean,
  skybox: boolean,
) => /* wgsl */ `
${environmentSkyWGSL(air, skybox)}
@group(2) @binding(4) var<uniform> environment: EnvironmentFrame;
${skybox ? '@group(2) @binding(5) var skyFaces: texture_cube<f32>;' : ''}
@group(2) @binding(6) var probeFaces: texture_2d_array<f32>;
@group(2) @binding(7) var environmentSampler: sampler;

${reflections ? reflectionWGSL : 'fn probeLight(world: vec3f, ray: vec3f, spread: f32) -> vec4f { return vec4f(0.0); }'}
`

const mipShader = /* wgsl */ `
struct Vertex { @builtin(position) position: vec4f, @location(0) uv: vec2f }
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var linearSampler: sampler;
@vertex fn vertex(@builtin(vertex_index) index: u32) -> Vertex {
  let p = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return Vertex(vec4f(p * 2.0 - 1.0, 0.0, 1.0), vec2f(p.x, 1.0 - p.y));
}
@fragment fn fragment(in: Vertex) -> @location(0) vec4f {
  return textureSampleLevel(source, linearSampler, in.uv, 0.0);
}
`

// pipeline keys depend on layout identity. a new camera can reuse every
// material on the device while keeping its textures and light probes local.
const layouts = new WeakMap<
  GPUDevice,
  Map<
    boolean,
    {
      layout: GPUBindGroupLayout
      empty: GPUBindGroupLayout
    }
  >
>()

export class EnvironmentGpu {
  /** gains the light probe lookup once a scene has some */
  shader: string
  readonly layout: GPUBindGroupLayout
  readonly emptyLayout: GPUBindGroupLayout
  readonly sampler: GPUSampler
  readonly emptySky: GPUTextureView
  readonly emptyProbe: GPUTextureView
  readonly emptyVolume?: GPUTextureView
  readonly mip: GPURenderPipeline
  readonly textureIds = new Set<number>()
  readonly neutral: GPUTexture

  static async create(
    device: GPUDevice,
    shadowEntries: readonly GPUBindGroupLayoutEntry[],
    lightProbes: boolean,
    air: boolean,
    reflections: boolean,
    format: GPUTextureFormat = 'rgba16float',
    skybox = true,
  ) {
    const mip = await cachedPostPipeline(device, `environment/mip/${format}`, () => {
      const module = device.createShaderModule({ code: mipShader })
      return {
        layout: 'auto',
        vertex: { module, entryPoint: 'vertex' },
        fragment: { module, entryPoint: 'fragment', targets: [{ format }] },
      }
    })
    return new EnvironmentGpu(
      device,
      shadowEntries,
      lightProbes,
      mip,
      environmentWGSL(air, reflections, skybox),
    )
  }

  private constructor(
    device: GPUDevice,
    shadowEntries: readonly GPUBindGroupLayoutEntry[],
    lightProbes: boolean,
    mip: GPURenderPipeline,
    shader: string,
  ) {
    this.shader = shader
    let cache = layouts.get(device)
    if (!cache) layouts.set(device, (cache = new Map()))
    let bindings = cache.get(lightProbes)
    if (!bindings) {
      const fragment = GPUShaderStage.FRAGMENT
      const layout = device.createBindGroupLayout({
        entries: [
          ...shadowEntries,
          {
            binding: 4,
            visibility: fragment,
            buffer: { type: 'uniform', minBindingSize: 272 },
          },
          { binding: 5, visibility: fragment, texture: { viewDimension: 'cube' } },
          { binding: 6, visibility: fragment, texture: { viewDimension: '2d-array' } },
          { binding: 7, visibility: fragment, sampler: { type: 'filtering' } },
          ...(lightProbes
            ? [
                { binding: 8, visibility: fragment, buffer: { minBindingSize: 272 } },
                { binding: 9, visibility: fragment, texture: {} },
                { binding: 10, visibility: fragment, texture: {} },
              ]
            : []),
        ],
      })
      bindings = { layout, empty: device.createBindGroupLayout({ entries: [] }) }
      cache.set(lightProbes, bindings)
    }
    this.layout = bindings.layout
    this.emptyLayout = bindings.empty
    this.sampler = device.createSampler({
      minFilter: 'linear',
      magFilter: 'linear',
      mipmapFilter: 'linear',
    })
    this.neutral = device.createTexture({
      size: [1, 1, 6],
      format: 'rgba8unorm',
      usage: GPUTextureUsage.TEXTURE_BINDING,
    })
    this.emptySky = this.neutral.createView({ dimension: 'cube' })
    this.emptyProbe = this.neutral.createView({ dimension: '2d-array' })
    // sent only with light probes: the engine binds 8 to 10 when it gets this
    if (lightProbes)
      this.emptyVolume = this.neutral.createView({ dimension: '2d', arrayLayerCount: 1 })
    this.mip = mip
  }

  assets(uploads: TextureUploads | undefined) {
    const cubes = []
    if (uploads)
      for (const id of this.textureIds) {
        if (recordOf(id)?.state !== 'ready') continue
        cubes.push({ id, view: uploads.get({ id, kind: 'cube', srgb: true }).view })
      }
    return {
      layout: this.layout,
      sampler: this.sampler,
      emptySky: this.emptySky,
      emptyProbe: this.emptyProbe,
      emptyVolume: this.emptyVolume,
      mip: this.mip,
      cubes,
    }
  }
}
