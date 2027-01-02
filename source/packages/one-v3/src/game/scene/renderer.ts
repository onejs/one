import tgpu, { type TgpuFn } from 'typegpu'
import * as d from 'typegpu/data'
import {
  compilePipelinesInWorkers,
  pipelinesInFlight,
} from '../../platform/compilePipelinesInWorkers'
import { gpuDevice } from '../../platform/gpuDevice'
import { isWebKitDevice } from '../../platform/webkit'
import { markUploaded, onAssetEvict, recordOf, release, touchAsset } from '../assets'
import { watchAssetReferences, type World } from '../world'
import {
  AmbientOcclusion,
  AreaLight,
  Camera,
  Cascades,
  ColorGrade,
  DepthOfField,
  DirectionalLight,
  meshStore,
  MotionBlur,
  OrthographicCamera,
  PerspectiveCamera,
  PlanarReflection,
  PointLight,
  renderMaterial,
  ScreenSpaceReflections,
  Shadow,
  ShadowBounds,
  SpotLight,
  standard,
  VolumetricFog,
  type AlphaMode,
  type Material,
  type MeshGeometry,
  meshLods,
} from './components'
import { Compute } from './compute'
import { Atmosphere, LightProbes, ReflectionProbe, Skybox } from './environment'
import { fogWGSL } from './fog'
import { sceneHooks } from './input'
import { CLUSTER_COUNT, CLUSTER_X, CLUSTER_Y, CLUSTER_Z, clusterShader } from './lighting'
import { lightingWGSL } from './lightingWGSL'
import { createOceanSurface, spectralSurface } from './oceanSurface'
import { maxHdr, PostStack, resolveHdrFormat } from './post'
import { resolveQuality, type Quality, type ResolvedQuality } from './quality'
import {
  attributeStride,
  LightInput,
  packVertexAttributes,
  Surface,
  SurfaceInput,
  VertexInput,
  VertexOutput,
} from './surface'
import { textureStore } from './texture'
import { unrollLoops } from './unrollLoops'
import { billboardBit, entityIndexMask } from './visibility'
import type { ambientOcclusionGpu } from './ambientOcclusionGpu'
import type { CameraMaterials } from './cameraMaterial'
import type { ComputeGpu } from './computeGpu'
import type { EffectGpu } from './effectGpu'
import type { EnvironmentGpu } from './environmentGpu'
import type { InstanceLevels } from './instanceLevels'
import type { LightProbesGpu } from './lightProbesGpu'
import type {
  MaterialMap,
  materialLayoutEntries,
  materialTextures,
} from './materialTextures'
import type { NativeScene } from './nativeScene'
import type { occlusionGpu } from './occlusionGpu'
import type { OceanWaves } from './ocean'
import type { RenderTargetGpu } from './renderTargetGpu'
import type { SsrGpu } from './ssrGpu'
import type { TextureUploads } from './textureGpu'
import type { volumetricFogGpu } from './volumetricFogGpu'

// tonemapped: false materials draw here after post, sRGB-encoded and premultiplied
const displayFormat: GPUTextureFormat = 'rgba8unorm'

type SkinGpu = typeof import('./skinGpu')

const batchStride = 256
const frameStride = 1024 // frame uniform stride aligned to 256 bytes for dynamic offsets
const maxFrameSlots = 64 // up to 8 cameras + 56 shadow atlas tiles per frame without aliasing
const noShadowCastBit = 0x10000000
const noShadowReceiveBit = 0x20000000

// Frame uniform layout (f32 words = 4 bytes each):
//   0..15   viewProj: mat4x4f
//  16..31   view: mat4x4f
//  32..35   camera: vec4f (eye.xyz, time)
//  36..39   skyZenith: vec4f (rgb, clouds)
//  40..43   skyHorizon: vec4f (rgb, oceanEnabled)
//  44..47   skyGround: vec4f (rgb, reflectionHeight)
//  48..51   ambient: vec4f (color.rgb, intensity)
//  52..55   fogColorNear: vec4f (rgb, near)
//  56..59   fogParams: vec4f (far, density, height, falloff)
//  60..63   renderParams: vec4f (texture bias, capacity, directionalCount, localLightCount)
//  64..67   clusterParams: vec4f (near, far, maxPerCluster, viewportWidth)
//  68..71   viewportParams: vec4f (viewportHeight, cloudSpeedX, cloudSpeedY, hemisphereFlag)
//  72..75   sunShadowParams: vec4f (cascadeCount, biasTexels, normalBiasTexels, softnessTexels)
//  76..79   sunShadowMeta: vec4f (shadowSize, filterKind, cascadeBlend, sunScatter)
//  80..83   cascadeSplits: vec4f
//  84..147  cascadeMats: array<mat4x4f, 4> (64 floats)
// 148..179  dirLights: array<DirLight, 4> (each 8 floats: toLight.xyz + illuminance, color.rgb + angularSize)
// 180..183  atlasParams: vec4f (atlasSize, fogSunScatter, orthoHeight, atlasTile)
// 184..187  displayParams: vec4f (inverse exposure: display-referred colors to scene light, environment diffuse, environment specular, unused)
// 188..191  clearColor: vec4f
// 192..195  viewportOrigin: vec4f (xy, unused zw)
const frameFloatCount = 196

// engines published before one of these refuse its id, so a scene names only what its world uses.
// append new components here
const laterComponents = [Compute, LightProbes, ScreenSpaceReflections]
const optionalLighting = [Atmosphere, ReflectionProbe, Skybox]

const geometryShader = (
  material: Partial<Material>,
  // the element type of an emitter's particle buffer, when the material draws particles
  particle: string | undefined,
  skin?: SkinGpu,
  pass?: 'motion' | 'shadow' | 'survey',
) => {
  const motion = pass === 'motion'
  const depthOnlyShadow = pass === 'shadow' && material.alpha !== 'mask'
  const positionOnly = Boolean(
    pass &&
    (motion || depthOnlyShadow) &&
    !material.vertex &&
    !material.particles &&
    !skin,
  )
  const includeShadows = pass === 'shadow' || (!pass && !material.shading)
  const includeClear = !pass && !material.shading
  return /* wgsl */ `
${lightingWGSL.structs}

struct MaterialUniform {
  color: vec4f,
  emissive: vec4f,     // rgb, alphaCutoff
  pbr: vec4f,          // roughness, metalness, surface index, multiply
  mapParams: vec4f,    // normal scale, glTF occlusion strength, clearcoat roughness, detailScale
  layers: vec4f,       // transmission, ior, thickness, clearcoat
  attenuation: vec4f,  // rgb, distance (0 when unattenuated)
  response: vec4f,     // dielectric f0, environmentIntensity, specular, detailStrength
}

struct Batch { offset: u32, tileIndex: u32 }

@group(0) @binding(0) var<uniform> frame: Frame;
${includeClear ? '@fragment fn cameraClear() -> @location(0) vec4f { return frame.clearColor; }' : ''}
@group(0) @binding(1) var<storage, read> current: array<f32>;
@group(0) @binding(3) var<storage, read> tint: array<f32>;
@group(0) @binding(4) var<storage, read> instances: array<u32>;
@group(0) @binding(5) var<storage, read> lights: array<GpuLight>;
@group(0) @binding(6) var<storage, read> clusterCounts: array<u32>;
@group(0) @binding(7) var<storage, read> clusterIndices: array<u32>;

@group(1) @binding(0) var<uniform> batch: Batch;
@group(1) @binding(1) var<uniform> matUniform: MaterialUniform;

@group(2) @binding(0) var shadowMap: texture_depth_2d_array;
@group(2) @binding(1) var shadowSampler: sampler_comparison;
@group(2) @binding(2) var shadowAtlas: texture_depth_2d;
@group(2) @binding(3) var<storage, read> atlasTiles: array<GpuAtlasTile>;

struct VertexIn {
  @location(0) position: vec3f,
  ${
    positionOnly
      ? ''
      : `@location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,`
  }
  ${skin?.skinInputs ?? ''}
  ${material.instances?.levels ? '@location(9) slot: u32,' : ''}
}
${particle ? `var<private> particle: ${particle};` : ''}

${
  motion && positionOnly
    ? `struct VertexOut {
  clip: vec4f,
  world: vec3f,
  entityFlags: u32,
}`
    : `struct VertexOut {
  @builtin(position) clip: vec4f,
  @location(0) world: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec4f,
  @location(3) emissive: f32,
  ${
    material.decal
      ? `@location(4) @interpolate(flat) local: vec3f,
  @location(5) @interpolate(flat) decalRow0: vec3f,
  @location(6) @interpolate(flat) decalRow1: vec3f,
  @location(7) @interpolate(flat) decalRow2: vec3f,`
      : `@location(4) local: vec3f,
  ${material.volume ? '@location(5) @interpolate(flat) localEye: vec3f,' : ''}
  ${material.ocean ? '@location(6) oceanDomain: vec2f,\n  @location(7) @interpolate(flat) seaLevel: f32,' : ''}`
  }
  @location(8) uv: vec2f,
  @location(9) custom: vec4f,
  @location(10) @interpolate(flat) instanceCustom: vec4f,
  @location(11) @interpolate(flat) entityFlags: u32,
  @location(12) uv1: vec2f,
}`
}

fn rotate(q: vec4f, v: vec3f) -> vec3f {
  let t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
}

fn vec3At(base: u32, e: u32) -> vec3f {
  let i = base + e * 3u;
  return vec3f(current[i], current[i + 1u], current[i + 2u]);
}

fn vec4At(base: u32, e: u32) -> vec4f {
  let i = base + e * 4u;
  return vec4f(current[i], current[i + 1u], current[i + 2u], current[i + 3u]);
}

fn eyePosition() -> vec3f {
  var eye = frame.camera.xyz;
  if (reflectionPass) { eye.y = 2.0 * frame.skyGround.w - eye.y; }
  return eye;
}

struct Placed { world: vec3f, normal: vec3f, entity: u32, flags: u32, localEye: vec3f, local: vec3f, transform: mat4x4f }
fn instanceEntry(instance: u32) -> u32 {
  if (generatedBatch) { return batch.offset; }
  return instances[batch.offset + instance];
}

fn place(position: vec3f, normal: vec3f, instance: u32) -> Placed {
  let entry = instanceEntry(instance);
  let e = entry & ${entityIndexMask}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${billboardBit}u) != 0u) {
    let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
    let up = normalize(vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y));
    let facing = mat3x3f(right, up, cross(right, up));
    out.world = facing * (position * s) + p;
    ${positionOnly ? '' : 'out.normal = normalize(facing * (normal / max(abs(s), vec3f(1e-5))));'}
    if (vertexHook || decalOutput) {
      out.local = position;
      out.transform = mat4x4f(vec4f(facing[0] * s.x, 0.0), vec4f(facing[1] * s.y, 0.0), vec4f(facing[2] * s.z, 0.0), vec4f(p, 1.0));
    }
    if (volumeOutput) { out.localEye = (transpose(facing) * (eyePosition() - p)) / s; }
    return out;
  }
  let q = vec4At(capacity * 3u, e);
  out.world = rotate(q, position * s) + p;
  ${positionOnly ? '' : 'out.normal = normalize(rotate(q, normal / max(abs(s), vec3f(1e-5))));'}
  if (vertexHook || decalOutput) {
    out.local = position;
    out.transform = mat4x4f(
      vec4f(rotate(q, vec3f(s.x, 0.0, 0.0)), 0.0),
      vec4f(rotate(q, vec3f(0.0, s.y, 0.0)), 0.0),
      vec4f(rotate(q, vec3f(0.0, 0.0, s.z)), 0.0),
      vec4f(p, 1.0),
    );
  }
  if (volumeOutput) { out.localEye = rotate(vec4f(-q.xyz, q.w), eyePosition() - p) / s; }
  return out;
}

${skin?.skinShader ?? ''}

${
  pass === 'shadow'
    ? ''
    : motion && positionOnly
      ? `fn geometryVertex(in: VertexIn, instance: u32) -> VertexOut {
  let placed = placeVertex(in, instance);
  let world = spectralDisplace(placed.world);
  return VertexOut(frame.viewProj * vec4f(world, 1.0), world, placed.flags);
}`
      : `${motion ? 'fn geometryVertex(in: VertexIn, instance: u32)' : '@vertex fn vertexMain(in: VertexIn, @builtin(instance_index) instance: u32)'} -> VertexOut {
  let placed = placeVertex(in, instance);
  let custom = instanceCustom(placed.entity);
  let vertex = materialVertex(in, placed, custom);
  let world = spectralDisplace(vertex.world);
  let capacity = u32(frame.renderParams.y);
  let e = placed.entity;
  var out: VertexOut;
  var projected = world;
  if (reflectionPass) { projected.y = 2.0 * frame.skyGround.w - world.y; }
  out.clip = frame.viewProj * vec4f(projected, 1.0);
  ${particle ? 'if (particle.positionSize.w <= 0.0) { out.clip = vec4f(2.0, 2.0, 2.0, 1.0); }' : ''}
  out.world = world;
  out.normal = vertex.normal;
  let entTint = select(vec4f(tint[e * 4u], tint[e * 4u + 1u], tint[e * 4u + 2u], tint[e * 4u + 3u]), vec4f(1.0), generatedBatch);
  out.color = vec4f(in.color, 1.0 - in.oneMinusAlpha) * entTint * matUniform.color ${particle ? '* particle.color' : ''};
  out.emissive = select(tint[capacity * 4u + e], 0.0, generatedBatch);
  ${
    material.decal
      ? `let da = placed.transform[0].xyz;
  let db = placed.transform[1].xyz;
  let dc = placed.transform[2].xyz;
  let det = dot(da, cross(db, dc));
  let invDet = select(1.0 / det, 0.0, abs(det) < 1e-12);
  out.decalRow0 = cross(db, dc) * invDet;
  // carry the projector origin until projectDecal reconstructs the local hit.
  out.local = placed.transform[3].xyz;
  out.decalRow1 = cross(dc, da) * invDet;
  out.decalRow2 = cross(da, db) * invDet;`
      : `out.local = in.position;
  ${material.volume ? 'out.localEye = placed.localEye;' : ''}
  ${material.ocean ? 'out.oceanDomain = placed.world.xz;\n  out.seaLevel = placed.world.y;' : ''}`
  }
  out.uv = in.uv;
  out.uv1 = in.uv1;
  out.custom = vertex.custom;
  out.instanceCustom = custom;
  out.entityFlags = placed.flags;
  return out;
}`
}

fn instanceCustom(entity: u32) -> vec4f {
  if (generatedBatch) { return vec4f(0.0); }
  let c = u32(frame.renderParams.y) * 5u + entity * 4u;
  return vec4f(tint[c], tint[c + 1u], tint[c + 2u], tint[c + 3u]);
}

${
  includeShadows
    ? depthOnlyShadow
      ? `override shadowLayer: u32 = 0u;

fn shadowClip(clip: vec4f, skip: bool) -> vec4f {
  let dropped = skip${particle ? ' || particle.positionSize.w <= 0.0' : ''};
  return select(clip, vec4f(2.0, 2.0, 2.0, 1.0), dropped);
}

@vertex fn shadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
  let placed = placeVertex(in, instance);
  let clip = frame.cascadeMats[shadowLayer] * vec4f(shadowPosition(in, placed), 1.0);
  return shadowClip(clip, (placed.flags & ${noShadowCastBit}u) != 0u);
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${noShadowCastBit}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowClip(clip, skip);
}`
      : `override shadowLayer: u32 = 0u;

struct ShadowVertex {
  @builtin(position) clip: vec4f,
  @location(0) uv: vec2f,
  @location(1) uv1: vec2f,
  @location(2) alpha: f32,
}

fn shadowVertex(in: VertexIn, entity: u32, clip: vec4f) -> ShadowVertex {
  return ShadowVertex(${particle ? 'select(clip, vec4f(2.0, 2.0, 2.0, 1.0), particle.positionSize.w <= 0.0)' : 'clip'},
    in.uv, in.uv1, (1.0 - in.oneMinusAlpha) * select(tint[entity * 4u + 3u], 1.0, generatedBatch) * matUniform.color.a ${particle ? '* particle.color.a' : ''});
}

@vertex fn shadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let clip = frame.cascadeMats[shadowLayer] * vec4f(shadowPosition(in, placed), 1.0);
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${noShadowCastBit}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${noShadowCastBit}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), skip));
}`
    : ''
}
`
}

const readSurface = /* wgsl */ `let view = normalize(eyePosition() - in.world);
  let screen = (in.clip.xy - frame.viewportOrigin.xy) / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, n, view, screen);`

// a data camera stores the surface value before entity glow, lighting or display conversion.
function dataShader(format: GPUTextureFormat, lit: boolean) {
  const type = format === 'r32uint' ? 'vec4u' : 'vec4f'
  return /* wgsl */ `
@fragment fn ${lit ? 'litMain' : 'unlitMain'}(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) ${type} {
  let n = normalize(in.normal)${lit ? ' * select(-1.0, 1.0, front)' : ''};
  ${readSurface}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  return ${type}(surf.color);
}
`
}

// EnvironmentLight lights with the sky gradient blurred over a cone (envLight), weighted by the
// split-sum environment brdf in its analytic fit (Karis, "Physically Based Shading on Mobile")
const lightingShader = (
  material: Partial<Material>,
  environment?: string,
  areaLight?: string,
  ssr?: string,
  earlyDiscard = true,
  probeMirror = true,
  dielectric = false,
  unitOcclusion = false,
  matteSpread = false,
  fullRough = false,
  localShadows = true,
  multiProbeVolumes = true,
  skipZeroAlpha = false,
  dirShadowMask = 7,
  dirShadowCascades = 4,
) => {
  const drop = earlyDiscard ? 'discard; return vec4f(0.0);' : 'discard;'
  if (
    material.alpha === 'multiply' &&
    material.shading === 'lit' &&
    !material.liquid &&
    !material.ocean &&
    !(material.transmission ?? 0)
  ) {
    return /* wgsl */ `
@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${
    material.decal
      ? `let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`
      : `let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`
  }
  ${readSurface}
  ${material.decal ? `if (!decalHit.valid || surf.color.a <= 0.001) { ${drop} }` : ''}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${drop} }
  return vec4f(surf.color.rgb * surf.color.a, surf.color.a);
}
`
  }
  const hasEnvSky = Boolean(environment?.includes('fn environmentSky('))
  let envCode = environment ?? ''
  if (!probeMirror && envCode.includes('let hasMirror = mirror.w > 0.0;')) {
    envCode = envCode.replace('let hasMirror = mirror.w > 0.0;', 'let hasMirror = false;')
  }
  if (!multiProbeVolumes && envCode.includes('if (volumes > 1u && covered < 1.0)')) {
    envCode = envCode.replaceAll(
      'if (volumes > 1u && covered < 1.0)',
      'if (false && covered < 1.0)',
    )
  }
  const lightInfo = material.light ? analyzeLightHook(material.light) : undefined
  const dirReject = material.light
    ? lightInfo?.minFacing
      ? `if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) ${lightInfo.minFacing.op} ${lightInfo.minFacing.value} && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }`
      : 'if (dl.dirIlluminance.w <= 0.0) { continue; }'
    : 'if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }'
  const dirShadowCond =
    material.light && !lightInfo?.usesShadow
      ? 'i == 0u && receivesShadow && coat > 0.0'
      : 'i == 0u && receivesShadow'
  const localShadowCond =
    material.light && !lightInfo?.usesShadow
      ? 'shadowSlot > 0u && receivesShadow && coat > 0.0'
      : 'shadowSlot > 0u && receivesShadow'
  const localFacingReject = !material.light
    ? 'if (dot(sn, toL) <= 0.0 && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }'
    : lightInfo?.minFacing
      ? lightInfo.minFacing.value === 0
        ? `if (dot(sn, toL) ${lightInfo.minFacing.op} 0.0 && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }`
        : `let ndlRaw = dot(sn, toL);
      if (ndlRaw <= 0.0 && ndlRaw * ndlRaw ${lightInfo.minFacing.op === '<' ? '>' : '>='} ${lightInfo.minFacing.value * lightInfo.minFacing.value} * max(distSq, 1e-4) && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }`
      : ''
  const evalLightCall = material.light
    ? lightInfo?.shadowZero
      ? `if (shadow > 0.0) {
      radiance += userLight(LightInput(albedo, sn, view, l, color, shadow, roughness, metalness, in.world));
      if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, color * shadow); }
    }`
      : `radiance += userLight(LightInput(albedo, sn, view, l, color, shadow, roughness, metalness, in.world));
    if (coat > 0.0 && shadow > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, color * shadow); }`
    : `if (shadow > 0.0) {
      let lux = color * shadow;
      radiance += evalBrdf(brdfView, sn, view, l, lux);
      if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, lux); }
    }`
  return /* wgsl */ `
${envCode}
${areaLight ?? ''}
${ssr ?? ''}
${
  areaLight
    ? `fn shadeLight(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, color: vec3f, shadow: f32, roughness: f32, metalness: f32, world: vec3f) -> vec3f {
  ${
    material.light
      ? 'return userLight(LightInput(albedo, n, v, l, color, shadow, roughness, metalness, world));'
      : dielectric
        ? `let ndv = max(dot(n, v), 0.0);
  let a = roughness * roughness;
  let bv = makeBrdfView(albedo, matUniform.response.x, matUniform.response.z, ndv, a * a, envBrdf(ndv, roughness));
  return evalBrdf(bv, n, v, l, color * shadow);`
        : `let ndv = max(dot(n, v), 0.0);
  let a = roughness * roughness;
  let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
  let f90 = mix(matUniform.response.z, 1.0, metalness);
  let bv = makeBrdfView(albedo, f0, f90, ndv, a * a, metalness, envBrdf(ndv, roughness));
  return evalBrdf(bv, n, v, l, color * shadow);`
  }
}`
    : ''
}
const PI: f32 = 3.14159265359;

fn distributionGGX(ndh: f32, roughness: f32) -> f32 {
  let a = roughness * roughness;
  let a2 = max(a * a, 1e-5);
  let d = ndh * ndh * (a2 - 1.0) + 1.0;
  return a2 / (PI * d * d);
}

// geometric specular antialiasing (Kaplanyan et al. 2016, as Filament does it):
// a normal that turns faster than a pixel widens the lobe, so thin curved
// highlights stop breaking into stair steps
fn filteredRoughness(roughness: f32, kernel: f32) -> f32 {
  let a = roughness * roughness;
  return sqrt(sqrt(clamp(a * a + kernel, 0.0, 1.0)));
}

fn envBrdf(ndv: f32, roughness: f32) -> vec2f {
  let r = roughness * vec4f(-1.0, -0.0275, -0.572, 0.022) + vec4f(1.0, 0.0425, 1.04, -0.04);
  let a = min(r.x * r.x, exp2(-9.28 * ndv)) * r.x + r.y;
  return vec2f(-1.04, 1.04) * a + r.zw;
}

// Lagarde & de Rousiers specular occlusion: keeps unoccluded surfaces intact while
// preventing shaded crevices and interiors from leaking bright outdoor sky reflections
fn specularOcclusion(ndv: f32, ao: f32, roughness: f32) -> f32 {
  if (ao >= 1.0) { return 1.0; }
  return clamp(pow(ndv + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
}

// height-correlated Smith GGX visibility (includes the 1 / (4 * ndv * ndl) denominator)
fn visSmithGGX(ndv: f32, ndl: f32, roughness: f32) -> f32 {
  let a = roughness * roughness;
  let a2 = max(a * a, 1e-5);
  let v = ndl * sqrt(ndv * ndv * (1.0 - a2) + a2);
  let l = ndv * sqrt(ndl * ndl * (1.0 - a2) + a2);
  return 0.5 / max(v + l, 1e-5);
}

fn fresnelSchlick(cosTheta: f32, f0: vec3f) -> vec3f {
  let u = clamp(1.0 - cosTheta, 0.0, 1.0);
  let u2 = u * u;
  return f0 + (1.0 - f0) * (u2 * u2 * u);
}

fn skyWeight(y: f32) -> vec2f {
  return vec2f(sqrt(clamp(-y, 0.0, 1.0)), smoothstep(0.0, 0.68, y));
}

fn skyColor(w: vec2f) -> vec3f {
  let horizon = frame.skyHorizon.rgb;
  return horizon + w.x * (frame.skyGround.rgb - horizon) + w.y * (frame.skyZenith.rgb - horizon);
}

// the diffuse end of the sky filter: a cone 1.3 radians wide, averaged round its axis.
fn skyWeightDiffuse(y: f32) -> vec2f {
  let g = saturate(((((0.005637 * y - 0.011778) * y + 0.031305) * y + 0.131684) * y - 0.446738) * y + 0.291770);
  let z = saturate(((((-0.031504 * y - 0.039394) * y - 0.005059) * y + 0.209028) * y + 0.473851) * y + 0.267971);
  return vec2f(g, z);
}

// skyWeight averaged over a cone. a box integrated in closed form fits the narrow end and eases
// into the diffuse end, within 0.025 of the true average.
fn skyWeightCone(y: f32, spread: f32) -> vec2f {
  let s2 = spread * spread;
  let around = sqrt(max(0.0, 1.0 - y * y));
  let middle = y * (1.0 - vec2f(0.1594, 0.2214) * s2);
  let reach = max(vec2f(0.8474, 1.0067) * (1.0 - vec2f(0.3655, 0.4034) * s2) * (spread * around), vec2f(0.001));
  let below = max(vec2f(reach.x, -reach.x) - middle.x, vec2f(0.0));
  let ground = below * sqrt(below);
  let above = middle.y + vec2f(reach.y, -reach.y);
  let t = saturate(above / 0.68);
  let zenith = 0.68 * t * t * t * (1.0 - 0.5 * t) + max(above - 0.68, vec2f(0.0));
  let box = vec2f((ground.x - ground.y) / (3.0 * reach.x), (zenith.x - zenith.y) / (2.0 * reach.y));
  let u = saturate((spread - vec2f(0.0376, 0.5307)) * vec2f(0.79214, 1.29988));
  return mix(box, skyWeightDiffuse(y), saturate(u * (vec2f(-0.0747, 0.1110) + vec2f(1.0747, 0.8890) * u)));
}

fn filteredSky(d: vec3f, spread: f32) -> vec3f {
  ${
    hasEnvSky
      ? `
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    var behind = vec3f(0.0);
    if (environment.skybox.w < 1.0) { behind = skyColor(skyWeight(d.y)); }
    return environmentSky(d, behind, spread);
  }
  `
      : ''
  }
  return skyColor(skyWeightCone(d.y, spread));
}

fn filteredSkyDiffuse(d: vec3f) -> vec3f {
  ${
    hasEnvSky
      ? `
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    var behind = vec3f(0.0);
    if (environment.skybox.w < 1.0) { behind = skyColor(skyWeight(d.y)); }
    return environmentSky(d, behind, 1.3);
  }
  `
      : ''
  }
  return skyColor(skyWeightDiffuse(d.y));
}

fn envLight(d: vec3f, spread: f32, world: vec3f) -> vec3f {
  ${
    environment
      ? `
  let probe = probeLight(world, d, spread);
  if (probe.a >= 1.0) { return probe.rgb * frame.displayParams.x; }
  return mix(filteredSky(d, spread), probe.rgb, probe.a) * frame.displayParams.x;
  `
      : 'return filteredSky(d, spread) * frame.displayParams.x;'
  }
}

fn envLightDiffuse(d: vec3f, world: vec3f) -> vec3f {
  ${
    environment
      ? `
  let probe = probeLight(world, d, 1.3);
  if (probe.a >= 1.0) { return probe.rgb * frame.displayParams.x; }
  return mix(filteredSkyDiffuse(d), probe.rgb, probe.a) * frame.displayParams.x;
  `
      : 'return filteredSkyDiffuse(d) * frame.displayParams.x;'
  }
}

// a screen hit already contains scene radiance. sky intensity only scales misses.
fn reflectionFromHit(in: VertexOut, ray: vec3f, roughness: f32, reflected: vec4f, hit: vec4f) -> vec3f {
  if (hit.a >= 1.0) { return hit.rgb; }
  ${
    probeMirror
      ? `let local = reflected * (1.0 - smoothstep(0.24, 0.62, roughness));
  var light = local.rgb;
  let gain = (1.0 - local.a) * frame.displayParams.z;`
      : `var light = vec3f(0.0);
  let gain = frame.displayParams.z;`
  }
  if (gain > 0.0) {
    light += ${matteSpread ? 'envLightDiffuse(ray, in.world)' : 'envLight(ray, min(1.3, roughness * roughness * 1.6), in.world)'} * gain;
  }
  return mix(light, hit.rgb, hit.a);
}

fn reflectionLight(in: VertexOut, ray: vec3f, n: vec3f, view: vec3f, roughness: f32, reflected: vec4f) -> vec3f {
  let hit = ${ssr ? 'traceSsr(in.world, ray, n, view, roughness, in.clip.xy)' : 'vec4f(0.0)'};
  return reflectionFromHit(in, ray, roughness, reflected, hit);
}

var<private> transmissionBase: vec3f;
var<private> transmissionRoughness: f32;

// the clear coat's specular lobe, already weighted by its own fresnel at the end
fn coatSpecular(n: vec3f, v: vec3f, l: vec3f, roughness: f32, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let ndv = max(dot(n, v), 0.001);
  let ndh = max(dot(n, normalize(v + l)), 0.0);
  let spec = distributionGGX(ndh, roughness) * visSmithGGX(ndv, ndl, roughness);
  return vec3f(spec) * radiance * ndl;
}

struct BrdfView {
  f0: ${dielectric ? 'f32' : 'vec3f'},
  df: ${dielectric ? 'f32' : 'vec3f'},
  ${fullRough ? '' : 'a2: f32,'}
  ndv: f32,
  ${fullRough ? '' : 'gvRoot: f32,'}
  a2Scale: ${dielectric ? 'f32' : 'vec3f'},
  diffBase: vec3f,
}

${
  dielectric
    ? `fn makeBrdfView(albedo: vec3f, f0: f32, f90: f32, ndvRaw: f32, a2In: f32, ab: vec2f) -> BrdfView {
  let ndv = max(ndvRaw, 0.001);
  ${fullRough ? '' : 'let a2 = max(a2In, 1e-5);\n  let gvRoot = sqrt(ndv * ndv * (1.0 - a2) + a2);'}
  let energyComp = 1.0 + f0 * (1.0 / max(ab.x + ab.y, 0.05) - 1.0);
  let diffBase = albedo * (1.0 / PI);
  return BrdfView(f0, f90 - f0, ${fullRough ? '' : 'a2, '}ndv, ${fullRough ? '' : 'gvRoot, '}${fullRough ? '(0.5 / PI) * energyComp' : 'a2 * (0.5 / PI) * energyComp'}, diffBase);
}

fn evalBrdf(bv: BrdfView, n: vec3f, v: vec3f, l: vec3f, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let h = normalize(v + l);
  let hdv = max(dot(h, v), 0.0);
  let u = clamp(1.0 - hdv, 0.0, 1.0);
  let u2 = u * u;
  let f = bv.f0 + bv.df * (u2 * u2 * u);
  ${
    fullRough
      ? 'let spec = (bv.a2Scale * f) / max(ndl + bv.ndv, 1e-5);'
      : `let ndh = max(dot(n, h), 0.0);
  let denom = ndh * ndh * (bv.a2 - 1.0) + 1.0;
  let gV = ndl * bv.gvRoot;
  let gL = bv.ndv * sqrt(ndl * ndl * (1.0 - bv.a2) + bv.a2);
  let spec = (bv.a2Scale * f) / (denom * denom * max(gV + gL, 1e-5));`
  }
  return (bv.diffBase * (1.0 - f) + vec3f(spec)) * (radiance * ndl);
}`
    : `fn makeBrdfView(albedo: vec3f, f0: vec3f, f90: f32, ndvRaw: f32, a2In: f32, metalness: f32, ab: vec2f) -> BrdfView {
  let ndv = max(ndvRaw, 0.001);
  ${fullRough ? '' : 'let a2 = max(a2In, 1e-5);\n  let gvRoot = sqrt(ndv * ndv * (1.0 - a2) + a2);'}
  // Turquin multi-scattering energy compensation restores rough-surface microfacet bounces
  let energyComp = vec3f(1.0) + f0 * (1.0 / max(ab.x + ab.y, 0.05) - 1.0);
  let diffBase = albedo * ((1.0 - metalness) / PI);
  return BrdfView(f0, vec3f(f90) - f0, ${fullRough ? '' : 'a2, '}ndv, ${fullRough ? '' : 'gvRoot, '}${fullRough ? '(0.5 / PI) * energyComp' : 'a2 * (0.5 / PI) * energyComp'}, diffBase);
}

fn evalBrdf(bv: BrdfView, n: vec3f, v: vec3f, l: vec3f, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let h = normalize(v + l);
  let hdv = max(dot(h, v), 0.0);
  let u = clamp(1.0 - hdv, 0.0, 1.0);
  let u2 = u * u;
  let f = bv.f0 + bv.df * (u2 * u2 * u);
  ${
    fullRough
      ? 'let spec = (bv.a2Scale * f) / max(ndl + bv.ndv, 1e-5);'
      : `let ndh = max(dot(n, h), 0.0);
  let denom = ndh * ndh * (bv.a2 - 1.0) + 1.0;
  let gV = ndl * bv.gvRoot;
  let gL = bv.ndv * sqrt(ndl * ndl * (1.0 - bv.a2) + bv.a2);
  let spec = (bv.a2Scale * f) / (denom * denom * max(gV + gL, 1e-5));`
  }
  let diff = (vec3f(1.0) - f) * bv.diffBase;
  return (diff + spec) * radiance * ndl;
}`
}

${lightingWGSL.directionalShadows(dirShadowMask, dirShadowCascades)}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vz = frame.view[0].z * world.x + frame.view[1].z * world.y + frame.view[2].z * world.z + frame.view[3].z;
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let cNear = min(max(near, 0.35), max(far * 0.25, near));
  let cFar = max(min(far, 96.0), cNear + 1.0);
  let depth = clamp(-vz, cNear, cFar);
  let zNorm = clamp((log2(depth) - log2(cNear)) / log2(cFar / cNear), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${CLUSTER_Z}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${CLUSTER_X})), ${CLUSTER_X - 1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${CLUSTER_Y})), ${CLUSTER_Y - 1}u);
  return cx + cy * ${CLUSTER_X}u + cz * ${CLUSTER_X * CLUSTER_Y}u;
}

@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${
    material.decal
      ? `let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`
      : `let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`
  }
  ${readSurface}
  let sn = normalize(surf.normal);
  ${
    fullRough
      ? ''
      : `let du = dpdx(sn);
  let dv = dpdy(sn);
  let normalKernel = min(0.3 * (dot(du, du) + dot(dv, dv)), 0.2);`
  }
  ${material.decal ? `if (!decalHit.valid || surf.color.a <= 0.001) { ${drop} }` : ''}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { ${drop} }
  ${skipZeroAlpha ? `if (surf.color.a <= 0.0) { ${drop} }` : ''}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${drop} }
  ${material.alpha === 'multiply' ? 'return vec4f(surf.color.rgb * surf.color.a, surf.color.a);' : ''}

  transmissionBase = surf.color.rgb;
  transmissionRoughness = surf.roughness;
  let albedo = surf.color.rgb * (1.0 - matUniform.layers.x);
  ${
    fullRough
      ? `let a2 = 1.0;
  let roughness = 1.0;`
      : `let r0 = clamp(surf.roughness, 0.04, 1.0);
  let a0 = r0 * r0;
  let a2 = clamp(a0 * a0 + normalKernel, 0.0, 1.0);
  let roughness = sqrt(sqrt(a2));`
  }
  let coat = ${material.clearcoat ? 'matUniform.layers.w' : '0.0'};
  let coatRoughness = ${material.clearcoat ? 'filteredRoughness(clamp(matUniform.mapParams.z, 0.04, 1.0), normalKernel)' : '1.0'};
  var coated = vec3f(0.0);
  let metalness = ${dielectric ? '0.0' : 'clamp(surf.metalness, 0.0, 1.0)'};
  let receivesShadow = (in.entityFlags & ${noShadowReceiveBit}u) == 0u;

  let reflDir = reflect(-view, sn);
  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * ${dielectric ? '' : '(1.0 - metalness * 0.85) * '}hemiColor * (frame.ambient.w / PI)${unitOcclusion ? '' : ' * surf.occlusion'};
  ${
    environment?.includes('fn bouncedLight(')
      ? probeMirror
        ? `let glossy = roughness < 0.62 || (coat > 0.0 && coatRoughness < 0.62);
  let indirect = bouncedLight(in.world, sn, vec4f(reflDir, select(0.0, 1.0, glossy)));
  let reflected = indirect.glossy;
  let covered = indirect.coverage;
  let bounced = indirect.diffuse.rgb / PI;
  radiance *= 1.0 - indirect.diffuse.a;`
        : `let indirect = bouncedLightDiffuse(in.world, sn);
  let reflected = vec4f(0.0);
  let covered = indirect.coverage;
  let bounced = indirect.diffuse.rgb / PI;
  radiance *= 1.0 - indirect.diffuse.a;`
      : 'let covered = 0.0; let reflected = vec4f(0.0); let bounced = vec3f(0.0);'
  }

  let ndv = max(dot(sn, view), 0.0);
  let ab = ${fullRough ? 'vec2f(0.4524, -0.0024)' : 'envBrdf(ndv, roughness)'};
  ${
    dielectric
      ? `let f0 = matUniform.response.x;
  let f90 = matUniform.response.z;
  ${material.light ? '' : 'let brdfView = makeBrdfView(albedo, f0, f90, ndv, a2, ab);'}`
      : `let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
  let f90 = mix(matUniform.response.z, 1.0, metalness);
  ${material.light ? '' : 'let brdfView = makeBrdfView(albedo, f0, f90, ndv, a2, metalness, ab);'}`
  }

  if (frame.displayParams.y + frame.displayParams.z + covered${ssr ? ' + ssrFrame.params.x' : ''} > 0.0) {
    ${
      dielectric
        ? `let fssEss = f0 * ab.x + ab.y * f90;
    let ems = max(1.0 - (ab.x + ab.y), 0.0);
    let fAvg = f0 + (1.0 - f0) / 21.0;
    let fms = fssEss * fAvg / max(1.0 - fAvg * ems, 0.05);
    let fmsEms = fms * ems;
    let kD = albedo * max(1.0 - fssEss - fmsEms, 0.0);`
        : `let fssEss = f0 * ab.x + ab.y * f90;
    let ems = max(1.0 - (ab.x + ab.y), 0.0);
    let fAvg = f0 + (1.0 - f0) / 21.0;
    let fms = fssEss * fAvg / max(vec3f(1.0) - fAvg * ems, vec3f(0.05));
    let fmsEms = fms * ems;
    let kD = albedo * (1.0 - metalness) * max(vec3f(1.0) - fssEss - fmsEms, vec3f(0.0));`
    }
    let horizon = clamp(1.0 + dot(reflDir, n), 0.0, 1.0);
    let diffOcc = ${unitOcclusion ? 'matUniform.response.y' : 'surf.occlusion * matUniform.response.y'};
    let specOcc = ${unitOcclusion ? '(horizon * horizon) * matUniform.response.y' : 'specularOcclusion(ndv, surf.occlusion, roughness) * (horizon * horizon) * matUniform.response.y'};
    var envDiff = bounced;
    let skyGain = (1.0 - covered) * frame.displayParams.y;
    if (skyGain > 0.0) { envDiff += envLightDiffuse(sn, in.world) * skyGain; }
    ${
      material.clearcoat && ssr
        ? `var envSpec: vec3f;
    var coatSpec = vec3f(0.0);
    if (coat > 0.0 && dot(sn, n) > 0.9995 && roughness < ssrFrame.params.w && coatRoughness < ssrFrame.params.w) {
      let ssrHit = traceSsrHit(in.world, reflDir, sn, view, min(roughness, coatRoughness), in.clip.xy);
      envSpec = reflectionFromHit(in, reflDir, roughness, reflected, shadeSsrHit(ssrHit, roughness));
      coatSpec = reflectionFromHit(in, reflDir, coatRoughness, reflected, shadeSsrHit(ssrHit, coatRoughness));
    } else {
      envSpec = reflectionLight(in, reflDir, sn, view, roughness, reflected);
      if (coat > 0.0) {
        let coatRefl = reflect(-view, n);
        coatSpec = reflectionLight(in, coatRefl, n, view, coatRoughness, reflected);
      }
    }
    radiance += kD * envDiff * diffOcc + (fssEss * envSpec + fmsEms * envDiff) * specOcc;
    if (coat > 0.0) {
      let coatOcc = ${unitOcclusion ? 'matUniform.response.y' : 'specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y'};
      coated += coatSpec * coatOcc;
    }`
        : `let envSpec = reflectionLight(in, reflDir, sn, view, roughness, reflected);
    radiance += kD * envDiff * diffOcc + (fssEss * envSpec + fmsEms * envDiff) * specOcc;
    if (coat > 0.0) {
      let coatRefl = reflect(-view, n);
      let coatOcc = ${unitOcclusion ? 'matUniform.response.y' : 'specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y'};
      coated += reflectionLight(in, coatRefl, n, view, coatRoughness, reflected) * coatOcc;
    }`
    }
  }

  let dirCount = u32(frame.renderParams.z);
  for (var i = 0u; i < dirCount; i++) {
    let dl = frame.dirLights[i];
    let l = dl.dirIlluminance.xyz;
    ${dirReject}
    var shadow = 1.0;
    if (${dirShadowCond}) {
      shadow = sampleDirectionalShadow(in.world, sn);
    }
    let color = dl.colorAngular.rgb * dl.dirIlluminance.w;
    ${evalLightCall}
  }

  let localCount = u32(frame.renderParams.w);
  if (localCount > 0u) {
    let cid = clusterIndexFor(in.clip, in.world);
    let count = clusterCounts[cid];
    let base = cid * u32(frame.clusterParams.z);
    for (var k = 0u; k < count; k++) {
      let li = clusterIndices[base + k];
      ${
        areaLight
          ? `let light = lights[li];
      if (light.outerKindShadowLayers.y >= 2u) {
        radiance += rectangleLight(light, in.world, albedo, sn, view, roughness, metalness);
        continue;
      }
      let pr = light.posRange;
      let toL = pr.xyz - in.world;
      let distSq = dot(toL, toL);
      let rangeSq = pr.w * pr.w;
      if (distSq >= rangeSq) { continue; }
      ${localFacingReject}
      let safeSq = max(distSq, 1e-4);
      let l = toL * inverseSqrt(safeSq);
      let kind = light.outerKindShadowLayers.y;
      var spot = 1.0;
      if (kind == 1u) {
        let cosAngle = dot(-l, light.dirInner.xyz);
        let outerCos = bitcast<f32>(light.outerKindShadowLayers.x);
        if (cosAngle <= outerCos) { continue; }
        spot = smoothstep(outerCos, light.dirInner.w, cosAngle);
      }
      let ci = light.colorIntensity;`
          : `let pr = lights[li].posRange;
      let toL = pr.xyz - in.world;
      let distSq = dot(toL, toL);
      let rangeSq = pr.w * pr.w;
      if (distSq >= rangeSq) { continue; }
      ${localFacingReject}
      let safeSq = max(distSq, 1e-4);
      let l = toL * inverseSqrt(safeSq);
      let kind = lights[li].outerKindShadowLayers.y;
      var spot = 1.0;
      if (kind == 1u) {
        let di = lights[li].dirInner;
        let cosAngle = dot(-l, di.xyz);
        let outerCos = bitcast<f32>(lights[li].outerKindShadowLayers.x);
        if (cosAngle <= outerCos) { continue; }
        spot = smoothstep(outerCos, di.w, cosAngle);
      }
      let ci = lights[li].colorIntensity;`
      }
      let r2 = safeSq / rangeSq;
      let win = max(1.0 - r2 * r2, 0.0);
      let atten = (win * win) / (distSq + 0.01);
      ${
        localShadows
          ? `var shadow = 1.0;
      let shadowSlot = ${areaLight ? 'light' : 'lights[li]'}.outerKindShadowLayers.z;
      if (${localShadowCond}) {
        let tileIdx = select(shadowSlot - 1u + cubeFaceIndex(-l), shadowSlot - 1u, kind == 1u);
        shadow = sampleAtlasShadow(tileIdx, in.world, sn);
      }`
          : 'let shadow = 1.0;'
      }
      let color = ci.rgb * (ci.w / (4.0 * PI)) * atten * spot;
      ${evalLightCall}
    }
  }

  if (coat > 0.0) {
    let fc = coat * fresnelSchlick(max(dot(n, view), 0.0), vec3f(0.04)).x;
    radiance = radiance * (1.0 - fc) + coated * fc;
  }
  radiance += surf.emissive * frame.displayParams.x + albedo * in.emissive * frame.displayParams.x;
  return blendColor(shade(radiance, surf.color.a, in, sn, view));
}
`
}

const fogHelpersWGSL = /* wgsl */ `
${fogWGSL}
fn mist(world: vec3f) -> f32 {
  let eye = eyePosition();
  return fogAmount(world - eye, eye, frame.fogColorNear.w, frame.fogParams, frame.camera.w);
}

fn fogRadianceFor(ray: vec3f) -> vec3f {
  var base = frame.fogColorNear.rgb;
  let scatter = max(frame.atlasParams.y, 0.0);
  if (scatter > 0.0 && u32(frame.renderParams.z) > 0u) {
    let sun = frame.dirLights[0];
    let sunDir = sun.dirIlluminance.xyz;
    let mu = max(dot(ray, sunDir), 0.0);
    let sunGlow = (pow(mu, 8.0) * 0.65 + pow(mu, 2.0) * 0.18) * scatter * smoothstep(-0.08, 0.15, sunDir.y);
    base += sun.colorAngular.rgb * sunGlow;
  }
  return base * frame.displayParams.x;
}
`

const surfaceShader = (
  decal?: Material['decal'],
  includeUnlit = true,
  earlyDiscard = true,
  volume = false,
  skipZeroAlpha = false,
  multiply = false,
) => {
  const drop = earlyDiscard ? 'discard; return vec4f(0.0);' : 'discard;'
  return /* wgsl */ `
${fogHelpersWGSL}

fn finish(rgb: vec3f, world: vec3f) -> vec3f {
  let eye = eyePosition();
  let offset = world - eye;
  let amount = fogAmount(offset, eye, frame.fogColorNear.w, frame.fogParams, frame.camera.w);
  if (amount <= 0.0) { return rgb; }
  return mix(rgb, fogRadianceFor(normalize(offset)), amount);
}

${
  decal
    ? /* wgsl */ `
struct DecalHit { vertex: VertexOut, valid: bool }

fn projectDecal(in: VertexOut) -> DecalHit {
  let viewport = max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let size = vec2i(textureDimensions(opaqueDepth));
  let at = clamp(vec2i(in.clip.xy), vec2i(0), size - 1);
  let z = textureLoad(opaqueDepth, at, 0);
  let ndc = ((in.clip.xy - frame.viewportOrigin.xy) / viewport) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
  let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
  let back = vec3f(frame.view[0].z, frame.view[1].z, frame.view[2].z);
  let eye = eyePosition();
  let vpX = vec3f(frame.viewProj[0].x, frame.viewProj[1].x, frame.viewProj[2].x);
  let vpY = vec3f(frame.viewProj[0].y, frame.viewProj[1].y, frame.viewProj[2].y);
  let vpZ = vec3f(frame.viewProj[0].z, frame.viewProj[1].z, frame.viewProj[2].z);
  let px = dot(vpX, right);
  let py = dot(vpY, up);
  let ox = dot(vpX, back);
  let oy = dot(vpY, back);
  let pz = dot(vpZ, back);
  let pw = (frame.viewProj * vec4f(eye, 1.0)).z;
  let ortho = frame.atlasParams.z > 0.0;
  let dist = select(
    pw / min(z + pz, -1e-6),
    (pw - z) / select(pz, -1e-6, abs(pz) < 1e-6),
    ortho,
  );
  let vx = select((ndc.x + ox) / px * dist, ndc.x / px, ortho);
  let vy = select((ndc.y + oy) / py * dist, ndc.y / py, ortho);
  let worldPos = eye + right * vx + up * vy - back * dist;
  let dpdxW = dpdx(worldPos);
  let dpdyW = dpdy(worldPos);
  let rel = worldPos - in.local;
  let localPos = vec3f(dot(in.decalRow0, rel), dot(in.decalRow1, rel), dot(in.decalRow2, rel));
  let valid = z < 1.0 && all(abs(localPos) <= vec3f(0.5));
  let projUp = normalize(in.decalRow1);
  let rawN = cross(dpdyW, dpdxW);
  let rawLenSq = dot(rawN, rawN);
  var surfN = select(projUp, rawN * inverseSqrt(max(rawLenSq, 1e-16)), rawLenSq > 1e-12);
  if (dot(surfN, eye - worldPos) < 0.0) { surfN = -surfN; }
  let angleMask = smoothstep(${decal.angleFade}, ${Math.min(decal.angleFade + 0.25, 0.99)}, abs(dot(surfN, projUp)));
  let edgeBorder = ${Math.max(decal.edgeFade, 0.001)};
  let boxEdge = max(abs(localPos.x), max(abs(localPos.y), abs(localPos.z)));
  let edgeMask = smoothstep(0.5, 0.5 - edgeBorder, boxEdge);
  var out = in;
  out.world = worldPos;
  out.local = localPos;
  out.normal = surfN;
  out.uv = localPos.xz + 0.5;
  out.uv1 = out.uv;
  out.color = vec4f(in.color.rgb, in.color.a * angleMask * edgeMask);
  return DecalHit(out, valid);
}
`
    : ''
}

${
  includeUnlit
    ? `@fragment fn unlitMain(inArg: VertexOut) -> @location(0) vec4f {
  ${
    decal
      ? `let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  let n = in.normal;`
      : volume
        ? `let in = inArg;
  let ray = normalize(in.local - in.localEye);
  let integrated = volumeScatter(in.color, in.local, ray, frame.camera.w);
  if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
  let scale = frame.displayParams.x;
  return blendColor(vec4f(integrated.rgb * scale, integrated.a * (1.0 - mist(in.world) * 0.72)));`
        : `let in = inArg;
  let n = normalize(in.normal);`
  }
  ${
    volume
      ? ''
      : `${readSurface}
  ${decal ? `if (!decalHit.valid || surf.color.a <= 0.001) { ${drop} }` : ''}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { ${drop} }
  ${skipZeroAlpha ? `if (surf.color.a <= 0.0) { ${drop} }` : ''}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${drop} }
  ${
    multiply
      ? 'return vec4f(surf.color.rgb * surf.color.a, surf.color.a);'
      : `let scale = frame.displayParams.x;
  return blendColor(shade((surf.color.rgb * (1.0 + in.emissive) + surf.emissive) * scale, surf.color.a, in, surf.normal, view));`
  }`
  }
}`
    : ''
}
`
}

const depthClearVertexWGSL = /* wgsl */ `
@vertex fn depthClearVertex(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  return vec4f(p, 1.0, 1.0);
}
`

const clearModuleCode = /* wgsl */ `
${lightingWGSL.structs}
@group(0) @binding(0) var<uniform> frame: Frame;
${depthClearVertexWGSL}
@fragment fn cameraClear() -> @location(0) vec4f { return frame.clearColor; }
`

const skyShader = (environment?: string) => /* wgsl */ `
${depthClearVertexWGSL}

struct SkyOut { @builtin(position) clip: vec4f, @location(0) ray: vec3f }
@vertex fn skyVertex(@builtin(vertex_index) i: u32) -> SkyOut {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
  let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
  let forward = -vec3f(frame.view[0].z, frame.view[1].z, frame.view[2].z);
  let projectedRight = vec3f(frame.viewProj[0].x, frame.viewProj[1].x, frame.viewProj[2].x);
  let projectedUp = vec3f(frame.viewProj[0].y, frame.viewProj[1].y, frame.viewProj[2].y);
  var out: SkyOut;
  out.clip = vec4f(p, 0.0, 1.0);
  out.ray = forward;
  if (frame.atlasParams.z <= 0.0) {
    out.ray += (p.x - dot(projectedRight, forward)) * right / max(dot(projectedRight, right), 1e-6)
      + (p.y - dot(projectedUp, forward)) * up / max(dot(projectedUp, up), 1e-6);
  }
  return out;
}

fn cloudHash(p: vec2f) -> f32 {
  let q = fract(vec3f(p.x, p.y, p.x) * 0.1031);
  let v = q + dot(q, q.yzx + 33.33);
  return fract((v.x + v.y) * v.z);
}

fn cloudNoise(p: vec2f) -> f32 {
  let i = floor(p);
  let x = fract(p);
  let u = x * x * (3.0 - 2.0 * x);
  return mix(mix(cloudHash(i), cloudHash(i + vec2f(1.0, 0.0)), u.x),
    mix(cloudHash(i + vec2f(0.0, 1.0)), cloudHash(i + vec2f(1.0, 1.0)), u.x), u.y);
}

fn skyRadiance(ray: vec3f, drawDiscs: bool) -> vec3f {
  let base = mix(frame.skyHorizon.rgb, frame.skyZenith.rgb, smoothstep(0.0, 0.68, ray.y));
  let skyScale = frame.displayParams.x;
  var col = base;
  let dirCount = u32(frame.renderParams.z);
  let clouds = frame.skyZenith.w;
  if (clouds > 0.001) {
    let uv = ray.xz * vec2f(1.3, 2.5) / max(0.15, ray.y + 0.2) + frame.viewportParams.yz * frame.camera.w;
    let bank = cloudNoise(uv * 1.35) * 0.75 + cloudNoise(uv * 3.8 + vec2f(4.0, 10.0)) * 0.25;
    let veil = smoothstep(1.0 - clouds * 0.8, 1.0 - clouds * 0.2, bank) * smoothstep(-0.04, 0.2, ray.y);
    var cloudTint = base * 0.75;
    if (dirCount > 0u) {
      let sun = max(0.0, dot(ray, frame.dirLights[0].dirIlluminance.xyz));
      cloudTint = mix(base * 0.64, frame.dirLights[0].colorAngular.rgb * 0.9, 0.12 + 0.48 * pow(sun, 6.0));
    }
    col = mix(col, cloudTint, veil * 0.82);
  }
  if (drawDiscs) {
    for (var i = 0u; i < dirCount; i++) {
      let dl = frame.dirLights[i];
      let ang = dl.colorAngular.w;
      if (ang <= 0.0) { continue; }
      let cosDot = dot(ray, dl.dirIlluminance.xyz);
      let cosEdge = cos(ang);
      let disc = smoothstep(cosEdge - 0.0004, cosEdge + 0.0001, cosDot);
      let halo = pow(max(0.0, cosDot), 12.0) * 0.16;
      col += dl.colorAngular.rgb * (halo + disc * 6.0);
    }
  }
  return ${environment?.includes('fn environmentSky(') ? 'environmentSky(ray, col, 0.0)' : 'col'} * skyScale;
}

@fragment fn skyFragment(in: SkyOut) -> @location(0) vec4f {
  let ray = normalize(in.ray) * vec3f(1.0, select(1.0, -1.0, reflectionPass), 1.0);
  var rgb = skyRadiance(ray, true);
  if (frame.fogParams.y > 0.0 || frame.fogParams.x > frame.fogColorNear.w) {
    let air = mist(eyePosition() + ray * max(45.0, frame.fogParams.x));
    rgb = mix(rgb, fogRadianceFor(ray), air * (1.0 - smoothstep(-0.02, 0.28, ray.y)));
  }
  let opacity = select(1.0, 0.0, reflectionPass);
  return vec4f(rgb, opacity);
}
`

function skyModuleCode(reflect: boolean, environment?: string) {
  return /* wgsl */ `
${lightingWGSL.structs}
@group(0) @binding(0) var<uniform> frame: Frame;
const reflectionPass: bool = ${reflect};
fn eyePosition() -> vec3f {
  var eye = frame.camera.xyz;
  if (reflectionPass) { eye.y = 2.0 * frame.skyGround.w - eye.y; }
  return eye;
}
${environment ?? ''}
${fogHelpersWGSL}
${skyShader(environment)}
`
}

const planarReflectionWGSL = /* wgsl */ `
@group(3) @binding(0) var reflectedColor: texture_2d<f32>;
@group(3) @binding(1) var reflectionSampler: sampler;

struct MirrorSample { color: vec3f, coverage: f32, edge: f32 }

fn mirroredAt(world: vec3f, normal: vec3f, warp: f32) -> MirrorSample {
  let projected = frame.viewProj * vec4f(world.x, frame.skyGround.w, world.z, 1.0);
  let screen = projected.xy / max(projected.w, 0.001) * vec2f(0.5, -0.5) + 0.5;
  let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
  let ripple = vec2f(dot(normal.xz, right.xz), dot(normal.xz, vec2f(-right.z, right.x)));
  let uv = screen + ripple * warp;
  let edge = min(uv, 1.0 - uv);
  let mask = smoothstep(0.0, 0.045, min(edge.x, edge.y));
  let reflected = textureSampleLevel(reflectedColor, reflectionSampler, uv, 0.0);
  return MirrorSample(reflected.rgb, reflected.a * mask, mask);
}

fn applyReflection(rgb: vec3f, world: vec3f, normal: vec3f, view: vec3f) -> vec3f {
  if (frame.reflectionEnabled == 0.0) { return rgb; }
  let reflected = mirroredAt(world, normal, 0.075);
  let grazing = 1.0 - clamp(dot(normal, view), 0.0, 1.0);
  let fresnel = 0.16 + 0.74 * grazing * grazing * grazing;
  return mix(rgb, reflected.color * vec3f(0.76, 0.90, 0.99), fresnel * reflected.edge);
}
`

const ordinaryShadeWGSL = /* wgsl */ `
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`

const liquidBindingsWGSL = (multisampled: boolean) => /* wgsl */ `
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${multisampled ? 'multisampled_' : ''}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`

// the solid scene, for a see-through material's own hook to read.
const sceneReadsWGSL = /* wgsl */ `
fn scene_pixelAt(uv: vec2f) -> vec2i {
  let size = max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let low = vec2i(frame.viewportOrigin.xy);
  return clamp(vec2i(frame.viewportOrigin.xy + uv * size), low, low + vec2i(size) - 1);
}
// the scene is stored exposed, and a surface's own colour is exposed after its hook.
fn scene_sourceAt(at: vec2i) -> vec4f {
  let color = textureLoad(opaqueColor, at, 0);
  return vec4f(color.rgb / max(frame.displayParams.x, 1e-6), color.a);
}
fn scene_depthAt(at: vec2i) -> f32 { return textureLoad(opaqueDepth, at, 0); }
// solves for the step along the view that lands on the scene's depth, under any projection.
fn scene_distanceBehind(world: vec3f, view: vec3f, screen: vec2f) -> f32 {
  let z = scene_depthAt(scene_pixelAt(screen));
  let here = frame.viewProj * vec4f(world, 1.0);
  let step = frame.viewProj * vec4f(-view, 0.0);
  return max((z * here.w - here.z) / max(step.z - z * step.w, 1e-7), 0.0);
}
`

// glTF transmission: the opaque scene seen through the surface, bent by ior across
// thickness, blurred by roughness and tinted by the volume, under the surface's own
// lighting whose diffuse share it replaces
const transmissionShadeWGSL = /* wgsl */ `
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  let layers = matUniform.layers;
  let size = vec2f(textureDimensions(opaqueColor));
  let viewport = max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let front = 1.0 / in.clip.w;
  let ray = refract(-view, normal, 1.0 / layers.y);
  let exit = frame.viewProj * vec4f(in.world + ray * layers.z, 1.0);
  let bent = frame.viewportOrigin + (exit.xy / max(exit.w, 0.001) * vec2f(0.5, -0.5) + 0.5) * viewport;
  let at = vec2i(clamp(bent, vec2f(0.0), size - 1.0));
  let clear = viewDepth(textureLoad(opaqueDepth, at, 0)) >= front - 0.001;
  let center = select(in.clip.xy, bent, clear) / size;
  let spread = transmissionRoughness * transmissionRoughness * clamp(layers.y * 2.0 - 2.0, 0.0, 1.0) * 0.05 * size.y;
  var under = textureSampleLevel(opaqueColor, reflectionSampler, center, 0.0).rgb;
  if (spread >= 1.0) {
    for (var k = 0.0; k < 8.0; k += 1.0) {
      let a = k * 2.39996 + 0.5;
      let r = sqrt((k + 0.5) / 8.0) * spread;
      under += textureSampleLevel(opaqueColor, reflectionSampler, center + vec2f(cos(a), sin(a)) * r / size, 0.0).rgb;
    }
    under /= 9.0;
  }
  let distance = matUniform.attenuation.w;
  let tint = select(vec3f(1.0), pow(max(matUniform.attenuation.rgb, vec3f(1e-4)), vec3f(layers.z / distance)), distance > 0.0);
  let f0 = pow((layers.y - 1.0) / (layers.y + 1.0), 2.0);
  let fresnel = fresnelSchlick(max(dot(normal, view), 0.0), vec3f(f0));
  let through = under * transmissionBase * tint * layers.x * (vec3f(1.0) - fresnel);
  return vec4f(finish(rgb + through, in.world), 1.0);
}
`

const oceanShadeWGSL = /* wgsl */ `
fn seaFresnel(cosine: f32) -> f32 {
  let grazing = 1.0 - clamp(cosine, 0.0, 1.0);
  let square = grazing * grazing;
  return 0.0204 + 0.9796 * (square * square * grazing);
}

fn sunGlints(n: vec3f, v: vec3f, variance: f32, shadow: f32) -> vec3f {
  if (u32(frame.renderParams.z) == 0u) { return vec3f(0.0); }
  let sun = frame.dirLights[0];
  let l = sun.dirIlluminance.xyz;
  let h = normalize(v + l);
  let nl = max(0.0, dot(n, l));
  let nv = max(0.07, dot(n, v));
  let nh = max(0.0, dot(n, h));
  let a2 = clamp(0.0017 + variance * 0.075, 0.0017, 0.10);
  let denom = 1.0 + (a2 - 1.0) * nh * nh;
  let d = a2 / (PI * denom * denom);
  let g = (2.0 * nv / (nv + sqrt(a2 + (1.0 - a2) * nv * nv))) *
    (2.0 * nl / (nl + sqrt(a2 + (1.0 - a2) * nl * nl)));
  let azimuth = dot(-v.xz, l.xz) / max(0.0001, length(v.xz) * length(l.xz));
  let sunPath = mix(0.065, 1.0, smoothstep(0.855, 0.991, azimuth));
  let energy = min(3.15, 2.45 * d * g * seaFresnel(dot(v, h)) / (4.0 * nv)) * sunPath;
  if (energy < 0.012) { return vec3f(0.0); }
  return sun.colorAngular.rgb * (sun.dirIlluminance.w / PI) * energy * shadow;
}

fn skyInAir(ray: vec3f) -> vec3f {
  let color = skyRadiance(ray, false);
  if (frame.fogParams.y <= 0.0) { return color; }
  let air = mist(eyePosition() + ray * min(45.0, frame.fogParams.x));
  let fogRadiance = frame.fogColorNear.rgb * frame.displayParams.x;
  return mix(color, fogRadiance, air * (1.0 - smoothstep(-0.17, 0.24, ray.y)));
}

fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  let scale = frame.displayParams.x;
  let sea = seaSurface(in.oceanDomain, in.seaLevel);
  let size = vec2f(textureDimensions(opaqueColor));
  let front = 1.0 / in.clip.w;
  let behind = viewDepth(textureLoad(opaqueDepth, vec2i(in.clip.xy), 0));
  let sight = length(in.world - eyePosition());
  let depth = max(0.0, behind - front) * sight / max(front, 0.01) * max(view.y, 0.02);
  let ray = refract(-view, sea.normal, 0.75019);
  let underwater = min(24.0, depth / max(0.18, -ray.y));
  let bottom = frame.viewProj * vec4f(in.world + ray * underwater, 1.0);
  let uv = in.clip.xy / size;
  let refracted = bottom.xy / max(0.01, bottom.w) * vec2f(0.5, -0.5) + 0.5;
  let bend = clamp(refracted, max(vec2f(0.0), uv - 0.063), min(vec2f(1.0), uv + 0.063));
  let sampleAt = vec2i(min(bend * size, size - 1.0));
  let valid = viewDepth(textureLoad(opaqueDepth, sampleAt, 0)) >= front - 0.025;
  let under = textureSampleLevel(opaqueColor, reflectionSampler, select(uv, bend, valid), 0.0).rgb;
  let transmittance = exp(-vec3f(0.78, 0.25, 0.38) * underwater);
  let transmitted = under * transmittance + rgb * (1.0 - transmittance);

  let reflectedRay = reflect(-view, sea.normal);
  let sky = skyRadiance(normalize(vec3f(reflectedRay.x, max(0.01, reflectedRay.y), reflectedRay.z)), false);
  var environment = sky;
  if (frame.reflectionEnabled > 0.0) {
    let mirror = mirroredAt(in.world, sea.normal, 0.105);
    environment = mix(sky, mirror.color, mirror.coverage);
  }
  let grazing = seaFresnel(dot(view, sea.normal));
  let hasSun = u32(frame.renderParams.z) > 0u;
  var backlit = 0.0;
  var sunNdl = 0.0;
  if (hasSun) {
    let sunDir = frame.dirLights[0].dirIlluminance.xyz;
    backlit = pow(max(0.0, dot(-view, sunDir)), 4.0)
      * smoothstep(0.12, 0.65, in.world.y - in.seaLevel) * (1.0 - grazing);
    sunNdl = max(0.0, dot(sea.normal, sunDir));
  }
  let baseRadiance = mix(transmitted, environment, grazing) + backlit * vec3f(0.017, 0.105, 0.081) * scale;
  let glint = sunGlints(sea.normal, view, sea.variance, 1.0);
  let foamWeight = clamp(sea.foam, 0.0, 1.0) * 0.67 * (1.0 - smoothstep(49.0, 135.0, sight));
  var sunShadow = 1.0;
  if (hasSun && frame.dirLights[0].dirIlluminance.w > 0.0 && (any(glint > vec3f(0.0)) || (foamWeight > 0.0 && sunNdl > 0.0))) {
    sunShadow = sampleDirectionalShadow(in.world, sea.normal);
  }
  let radiance = baseRadiance + glint * sunShadow;
  let air = mist(in.world) * smoothstep(25.0, 112.0, sight);
  var lit = mix(radiance, frame.fogColorNear.rgb * scale, air);
  if (sight > 82.0) {
    lit = mix(lit, skyInAir(-view), smoothstep(82.0, 165.0, sight));
  }
  // foam is a rough white surface, lit by the sky and the sun like any other, so it dims at night
  var whitecaps = lit;
  if (foamWeight > 0.0) {
    var foamLight = select(
      frame.ambient.rgb,
      mix(frame.skyGround.rgb, frame.skyZenith.rgb, sea.normal.y * 0.5 + 0.5) * frame.ambient.rgb,
      frame.viewportParams.w > 0.5,
    ) * frame.ambient.w;
    if (hasSun && sunNdl > 0.0) {
      let sun = frame.dirLights[0];
      foamLight += sun.colorAngular.rgb * sun.dirIlluminance.w * sunNdl * sunShadow;
    }
    let caps = vec3f(0.36, 0.4, 0.39) * foamLight / PI;
    whitecaps = mix(lit, caps, foamWeight);
  }
  let surface = liquidSurface(vec4f(whitecaps / scale, 1.0), in.world, sea.normal, view, frame.camera.w, depth);
  return vec4f(surface.rgb * scale, surface.a);
}
`

const identityHooks = {
  volume: tgpu.fn(
    [d.vec4f, d.vec3f, d.vec3f, d.f32],
    d.vec4f,
  )`(c, p, r, t) { return c; }`,
  liquid: tgpu.fn(
    [d.vec4f, d.vec3f, d.vec3f, d.vec3f, d.f32, d.f32],
    d.vec4f,
  )`(c, w, n, v, t, d) { return c; }`,
  ocean: tgpu.fn([d.vec3f, d.f32], d.vec3f)`(w, t) { return vec3f(0.0); }`,
}

const defaultSurfaceHook = tgpu.fn([SurfaceInput], Surface)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({ Surface })

// resolving a material's WGSL is the costly part of building its pipelines; a remounted
// Scene.View or a second world reuses the code, layouts, and compiled pipelines on the device.
const resolvedModules = new Map<string, { keys: readonly unknown[]; code: string }[]>()

let nextLayoutId = 1
const layoutIds = new WeakMap<GPUBindGroupLayout, number>()
function layoutId(layout: GPUBindGroupLayout): number {
  let id = layoutIds.get(layout)
  if (id === undefined) {
    id = nextLayoutId++
    layoutIds.set(layout, id)
  }
  return id
}

type CoreBasePipelines = {
  atlasShadow: GPURenderPipeline
  atlasClear: GPURenderPipeline
  cluster: GPUComputePipeline
}

type CoreMsaaPipelines = {
  clear: [GPURenderPipeline, GPURenderPipeline]
}

// the surfaces one lit program holds. a draw picks its own by index.
type SurfaceGroup = NonNullable<Material['surface']>[]

type SurfaceSlot = { group: SurfaceGroup; index: number }

// perf: webkit builds every program on the visitor's device, about 780 ms each on an
// iPhone Air, and a surface sharing one adds about 4 ms. other hosts ship or cache their
// programs, and larger groups drive up fragment cost on tile-based GPUs.
const surfacesPerProgram = (device: GPUDevice) => (isWebKitDevice(device) ? 8 : 2)

// grouped materials share the same geometry and lighting template. resolve only
// the hooks here so compiling the group is the first time we build its full program.
const hookSources = new WeakMap<TgpuFn, string>()
function hookSource(hook: TgpuFn | undefined) {
  if (!hook) return ''
  let code = hookSources.get(hook)
  if (code === undefined) {
    code = tgpu.resolve([hook], { names: 'random' })
    hookSources.set(hook, code)
  }
  return code
}

const stripWgslComments = (code: string) =>
  code.replace(/\/\*[\s\S]*?\*\/|\/\/[^\n]*/g, '')

const wgslHasDerivatives = (clean: string) =>
  /\b(?:dpdx|dpdy|fwidth)(?:Coarse|Fine)?\s*\(|\btextureSample(?:Bias|Compare)?\s*\(/.test(
    clean,
  )

const hookHasDerivatives = (hook: TgpuFn | undefined) => {
  if (!hook) return false
  return wgslHasDerivatives(stripWgslComments(hookSource(hook)))
}

function splitTopLevelArgs(argList: string): string[] {
  const args: string[] = []
  let depth = 0
  let start = 0
  for (let i = 0; i < argList.length; i++) {
    const ch = argList[i]
    if (ch === '(' || ch === '[' || ch === '{') depth++
    else if (ch === ')' || ch === ']' || ch === '}') depth--
    else if (ch === ',' && depth === 0) {
      args.push(argList.slice(start, i).trim())
      start = i + 1
    }
  }
  args.push(argList.slice(start).trim())
  return args
}

// static bounds on a surface hook's returned roughness, metalness and occlusion.
type Interval = readonly [number, number]
const TOP: Interval = [-Infinity, Infinity]

type SurfaceProfile = {
  readonly minRoughness: (inputRoughness: number) => number
  readonly preservesInput: boolean
  readonly zeroMetalness: boolean
  readonly preservesMetalness: boolean
  readonly unitOcclusion: boolean
  readonly preservesOcclusion: boolean
  readonly hasDerivatives: boolean
}
const fallbackSurfaceProfile: SurfaceProfile = {
  minRoughness: () => 0,
  preservesInput: false,
  zeroMetalness: false,
  preservesMetalness: false,
  unitOcclusion: false,
  preservesOcclusion: false,
  hasDerivatives: true,
}
const passthroughSurfaceProfile: SurfaceProfile = {
  minRoughness: (r) => Math.max(0, Math.min(1, r)),
  preservesInput: true,
  zeroMetalness: false,
  preservesMetalness: true,
  unitOcclusion: false,
  preservesOcclusion: true,
  hasDerivatives: false,
}
const surfaceProfiles = new WeakMap<TgpuFn, SurfaceProfile>()
const surfaceProfilesUnorm = new WeakMap<TgpuFn, SurfaceProfile>()

function parseWgslNonNegFloat(expr: string): number | undefined {
  const match = expr.match(/^(?:(\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?[fh]?)$/)
  if (!match) return undefined
  const value = Number(match[1])
  return Number.isFinite(value) ? value : undefined
}

function iv(lo: number, hi: number): Interval {
  return Number.isNaN(lo) || Number.isNaN(hi) || lo > hi ? TOP : [lo, hi]
}
function ivAdd(a: Interval, b: Interval): Interval {
  return iv(a[0] + b[0], a[1] + b[1])
}
function ivSub(a: Interval, b: Interval): Interval {
  return iv(a[0] - b[1], a[1] - b[0])
}
function ivNeg(a: Interval): Interval {
  return iv(-a[1], -a[0])
}
function ivMul(a: Interval, b: Interval): Interval {
  if (
    (!Number.isFinite(a[0]) || !Number.isFinite(a[1])) &&
    (b[0] === 0 || b[1] === 0 || (b[0] < 0 && b[1] > 0))
  )
    return TOP
  if (
    (!Number.isFinite(b[0]) || !Number.isFinite(b[1])) &&
    (a[0] === 0 || a[1] === 0 || (a[0] < 0 && a[1] > 0))
  )
    return TOP
  const p1 = a[0] * b[0]
  const p2 = a[0] * b[1]
  const p3 = a[1] * b[0]
  const p4 = a[1] * b[1]
  return iv(Math.min(p1, p2, p3, p4), Math.max(p1, p2, p3, p4))
}
function ivDiv(a: Interval, b: Interval): Interval {
  if (b[0] > 0 || b[1] < 0) return ivMul(a, [1 / b[1], 1 / b[0]])
  return TOP
}
function ivJoin(a: Interval, b: Interval): Interval {
  return iv(Math.min(a[0], b[0]), Math.max(a[1], b[1]))
}
function ivClamp(x: Interval, lo: Interval, hi: Interval): Interval {
  if (lo[1] <= hi[0]) {
    return iv(
      Math.max(lo[0], Math.min(hi[1], x[0])),
      Math.min(hi[1], Math.max(lo[0], x[1])),
    )
  }
  if (lo[0] <= hi[1]) return iv(Math.min(lo[0], hi[0]), Math.max(lo[1], hi[1]))
  return TOP
}
function ivMix(a: Interval, b: Interval, t: Interval): Interval {
  if (t[0] >= 0 && t[1] <= 1) {
    if (t[0] === t[1]) return ivAdd(ivMul(a, [1 - t[0], 1 - t[0]]), ivMul(b, t))
    return iv(Math.min(a[0], b[0]), Math.max(a[1], b[1]))
  }
  return ivAdd(a, ivMul(ivSub(b, a), t))
}

function stripOuterParens(expr: string): string {
  let e = expr.trim()
  while (e.startsWith('(') && e.endsWith(')')) {
    let depth = 0
    let wraps = true
    for (let i = 0; i < e.length - 1; i++) {
      if (e[i] === '(') depth++
      else if (e[i] === ')') {
        depth--
        if (depth === 0) {
          wraps = false
          break
        }
      }
    }
    if (!wraps) break
    e = e.slice(1, -1).trim()
  }
  return e
}

function findMatchingDelim(
  src: string,
  openIdx: number,
  open: string,
  close: string,
): number {
  let depth = 0
  for (let i = openIdx; i < src.length; i++) {
    const ch = src[i]
    if (ch === open) depth++
    else if (ch === close) {
      depth--
      if (depth === 0) return i
    }
  }
  return -1
}

function findTopLevelBinary(e: string, ops: string): number {
  let paren = 0
  let bracket = 0
  for (let i = e.length - 1; i >= 0; i--) {
    const ch = e[i]!
    if (ch === ')') paren++
    else if (ch === '(') paren--
    else if (ch === ']') bracket++
    else if (ch === '[') bracket--
    else if (paren === 0 && bracket === 0 && ops.includes(ch)) {
      let j = i - 1
      while (j >= 0 && /\s/.test(e[j]!)) j--
      if (j < 0) continue
      const prev = e[j]!
      if ('(,[+-*/?:=<>!&|'.includes(prev)) continue
      if (
        (ch === '+' || ch === '-') &&
        (prev === 'e' || prev === 'E') &&
        j > 0 &&
        /\d/.test(e[j - 1]!)
      )
        continue
      return i
    }
  }
  return -1
}

function evalWgslInterval(
  raw: string,
  env: ReadonlyMap<string, Interval>,
  helpers: ReadonlyMap<string, Interval>,
  inputRough: string,
  inputRoughVal: number,
  unormTex = false,
  depth = 0,
): Interval {
  if (depth > 32) return TOP
  const e = stripOuterParens(raw)
  if (!e) return TOP
  if (e === inputRough) return [inputRoughVal, inputRoughVal]
  const addIdx = findTopLevelBinary(e, '+-')
  if (addIdx > 0) {
    const lhsRaw = stripOuterParens(e.slice(0, addIdx))
    const rhsRaw = stripOuterParens(e.slice(addIdx + 1))
    if (
      e[addIdx] === '-' &&
      ((/^\w+$/.test(lhsRaw) &&
        /^\w+$/.test(rhsRaw) &&
        env.has(`@floor:${rhsRaw}:${lhsRaw}`)) ||
        rhsRaw === `floor(${lhsRaw})`)
    ) {
      return [0, 1]
    }
    const a = evalWgslInterval(
      lhsRaw,
      env,
      helpers,
      inputRough,
      inputRoughVal,
      unormTex,
      depth + 1,
    )
    const b = evalWgslInterval(
      rhsRaw,
      env,
      helpers,
      inputRough,
      inputRoughVal,
      unormTex,
      depth + 1,
    )
    return e[addIdx] === '+' ? ivAdd(a, b) : ivSub(a, b)
  }
  const mulIdx = findTopLevelBinary(e, '*/')
  if (mulIdx > 0) {
    const a = evalWgslInterval(
      e.slice(0, mulIdx),
      env,
      helpers,
      inputRough,
      inputRoughVal,
      unormTex,
      depth + 1,
    )
    const b = evalWgslInterval(
      e.slice(mulIdx + 1),
      env,
      helpers,
      inputRough,
      inputRoughVal,
      unormTex,
      depth + 1,
    )
    return e[mulIdx] === '*' ? ivMul(a, b) : ivDiv(a, b)
  }
  if (e[0] === '-')
    return ivNeg(
      evalWgslInterval(
        e.slice(1),
        env,
        helpers,
        inputRough,
        inputRoughVal,
        unormTex,
        depth + 1,
      ),
    )
  if (e[0] === '+')
    return evalWgslInterval(
      e.slice(1),
      env,
      helpers,
      inputRough,
      inputRoughVal,
      unormTex,
      depth + 1,
    )
  const lit = parseWgslNonNegFloat(e)
  if (lit !== undefined) return [lit, lit]
  if (/^\w+$/.test(e)) return env.get(e) ?? TOP
  const comp = e.match(/^(\w+(?:\.\w+)?)\.[xyz]$/)
  if (
    comp &&
    (env.get(`@unit:${comp[1]!}`) !== undefined ||
      comp[1] === `${inputRough.slice(0, -10)}.normal` ||
      comp[1] === `${inputRough.slice(0, -10)}.view`)
  )
    return [-1, 1]
  if (unormTex) {
    const tex = e.match(/^(?:textureSample(?:Level|Bias)?|textureLoad)\s*\(/)
    if (tex) {
      const close = findMatchingDelim(e, tex[0].length - 1, '(', ')')
      if (close > 0 && /^(?:\.[rgbaxyzw])?$/.test(e.slice(close + 1).trim())) {
        return [0, 1]
      }
    }
  }
  const call = e.match(/^(\w+)\s*\(/)
  if (call && findMatchingDelim(e, call[0].length - 1, '(', ')') === e.length - 1) {
    const fn = call[1]!
    const parts = splitTopLevelArgs(e.slice(call[0].length, -1))
    const arg = (i: number) =>
      evalWgslInterval(
        parts[i]!,
        env,
        helpers,
        inputRough,
        inputRoughVal,
        unormTex,
        depth + 1,
      )
    if (fn === 'f32' && parts.length === 1) return arg(0)
    if ((fn === 'sin' || fn === 'cos') && parts.length === 1) return [-1, 1]
    if (fn === 'fract' && parts.length === 1) return [0, 1]
    if (fn === 'smoothstep' && parts.length === 3) return [0, 1]
    if (fn === 'step' && parts.length === 2) return [0, 1]
    if (fn === 'saturate' && parts.length === 1) return ivClamp(arg(0), [0, 0], [1, 1])
    if (fn === 'abs' && parts.length === 1) {
      const a = arg(0)
      if (a[0] >= 0) return a
      if (a[1] <= 0) return ivNeg(a)
      return iv(0, Math.max(-a[0], a[1]))
    }
    if (fn === 'sqrt' && parts.length === 1) {
      const a = arg(0)
      return a[0] >= 0 ? iv(Math.sqrt(a[0]), Math.sqrt(a[1])) : TOP
    }
    if (fn === 'floor' && parts.length === 1) {
      const a = arg(0)
      return iv(Math.floor(a[0]), Math.floor(a[1]))
    }
    if (fn === 'ceil' && parts.length === 1) {
      const a = arg(0)
      return iv(Math.ceil(a[0]), Math.ceil(a[1]))
    }
    if (fn === 'round' && parts.length === 1) {
      const a = arg(0)
      return iv(Math.round(a[0]), Math.round(a[1]))
    }
    if (fn === 'clamp' && parts.length === 3) return ivClamp(arg(0), arg(1), arg(2))
    if (fn === 'min' && parts.length === 2) {
      const a = arg(0)
      const b = arg(1)
      return iv(Math.min(a[0], b[0]), Math.min(a[1], b[1]))
    }
    if (fn === 'max' && parts.length === 2) {
      const a = arg(0)
      const b = arg(1)
      return iv(Math.max(a[0], b[0]), Math.max(a[1], b[1]))
    }
    if (fn === 'select' && parts.length === 3) return ivJoin(arg(0), arg(1))
    if (fn === 'mix' && parts.length === 3) return ivMix(arg(0), arg(1), arg(2))
    if (fn === 'pow' && parts.length === 2) {
      const a = arg(0)
      const b = arg(1)
      if (a[0] >= 0 && Number.isFinite(b[0]) && b[0] === b[1] && b[0] > 0)
        return iv(a[0] ** b[0], a[1] ** b[0])
      return TOP
    }
    const helper = helpers.get(fn)
    if (helper) return helper
  }
  return TOP
}

function widenMutatedVars(block: string, env: Map<string, Interval>) {
  for (const m of block.matchAll(/\b(\w+)\s*(?:[+\-*/%&|^]?=(?!=)|\+\+|--)/g)) {
    env.set(m[1]!, TOP)
    env.delete(`@unit:${m[1]!}`)
  }
  for (const m of block.matchAll(/&\s*(\w+)\b/g)) {
    env.set(m[1]!, TOP)
    env.delete(`@unit:${m[1]!}`)
  }
}

function joinEnvs(envs: Map<string, Interval>[]): Map<string, Interval> {
  const out = new Map<string, Interval>()
  const keys = new Set<string>()
  for (const e of envs) for (const k of e.keys()) keys.add(k)
  for (const k of keys) {
    let acc: Interval | undefined
    for (const e of envs) {
      const v = e.get(k) ?? TOP
      acc = acc ? ivJoin(acc, v) : v
    }
    out.set(k, acc ?? TOP)
  }
  return out
}

function walkWgslBlock(
  src: string,
  env: Map<string, Interval>,
  helpers: ReadonlyMap<string, Interval>,
  inputRough: string,
  inputRoughVal: number,
  onReturn: (expr: string, env: ReadonlyMap<string, Interval>) => void,
  unormTex = false,
): boolean {
  let i = 0
  const n = src.length
  const skipWs = () => {
    while (i < n && (/\s/.test(src[i]!) || src[i] === ';')) i++
  }
  const keywordAt = (kw: string) =>
    src.startsWith(kw, i) && (i + kw.length >= n || !/\w/.test(src[i + kw.length]!))
  while (true) {
    skipWs()
    if (i >= n) return false
    if (src[i] === '{') {
      const close = findMatchingDelim(src, i, '{', '}')
      if (close < 0) return false
      const sub = new Map(env)
      const term = walkWgslBlock(
        src.slice(i + 1, close),
        sub,
        helpers,
        inputRough,
        inputRoughVal,
        onReturn,
        unormTex,
      )
      for (const k of env.keys()) if (sub.has(k)) env.set(k, sub.get(k)!)
      i = close + 1
      if (term) return true
      continue
    }
    if (keywordAt('if')) {
      const branches: { body: string; cond: string }[] = []
      let elseBody: string | undefined
      let ok = true
      while (true) {
        const afterKw = i + 2
        const openBrace = (() => {
          let p = afterKw
          let par = 0
          while (p < n) {
            const c = src[p]!
            if (c === '(') par++
            else if (c === ')') par--
            else if (c === '{' && par === 0) return p
            p++
          }
          return -1
        })()
        if (openBrace < 0) {
          ok = false
          break
        }
        const closeBrace = findMatchingDelim(src, openBrace, '{', '}')
        if (closeBrace < 0) {
          ok = false
          break
        }
        branches.push({
          cond: src.slice(afterKw, openBrace),
          body: src.slice(openBrace + 1, closeBrace),
        })
        i = closeBrace + 1
        while (i < n && /\s/.test(src[i]!)) i++
        if (!keywordAt('else')) break
        i += 4
        while (i < n && /\s/.test(src[i]!)) i++
        if (keywordAt('if')) continue
        if (src[i] === '{') {
          const eClose = findMatchingDelim(src, i, '{', '}')
          if (eClose < 0) {
            ok = false
            break
          }
          elseBody = src.slice(i + 1, eClose)
          i = eClose + 1
        } else {
          ok = false
        }
        break
      }
      if (!ok) {
        widenMutatedVars(src.slice(i), env)
        return false
      }
      const live: Map<string, Interval>[] = []
      const base = new Map(env)
      for (const br of branches) {
        widenMutatedVars(br.cond, base)
        const bEnv = new Map(base)
        const term = walkWgslBlock(
          br.body,
          bEnv,
          helpers,
          inputRough,
          inputRoughVal,
          onReturn,
          unormTex,
        )
        if (!term) live.push(bEnv)
      }
      if (elseBody !== undefined) {
        const eEnv = new Map(base)
        const term = walkWgslBlock(
          elseBody,
          eEnv,
          helpers,
          inputRough,
          inputRoughVal,
          onReturn,
          unormTex,
        )
        if (!term) live.push(eEnv)
      } else {
        live.push(base)
      }
      if (!live.length) return true
      const joined = joinEnvs(live)
      for (const k of env.keys()) env.set(k, joined.get(k) ?? TOP)
      continue
    }
    if (
      keywordAt('for') ||
      keywordAt('while') ||
      keywordAt('loop') ||
      keywordAt('switch')
    ) {
      let open = i
      let par = 0
      while (open < n) {
        const c = src[open]!
        if (c === '(') par++
        else if (c === ')') par--
        else if (c === '{' && par === 0) break
        open++
      }
      const close = open < n ? findMatchingDelim(src, open, '{', '}') : -1
      if (close < 0) {
        widenMutatedVars(src.slice(i), env)
        return false
      }
      const chunk = src.slice(i, close + 1)
      widenMutatedVars(chunk, env)
      // still inspect any return statements inside the loop with widened variables
      for (const m of chunk.matchAll(/\breturn\s+([^;]+);/g)) onReturn(m[1]!.trim(), env)
      i = close + 1
      continue
    }
    // simple statement ending at ';'
    let semi = i
    let par = 0
    let br = 0
    while (semi < n) {
      const c = src[semi]!
      if (c === '(') par++
      else if (c === ')') par--
      else if (c === '{') br++
      else if (c === '}') br--
      else if (c === ';' && par === 0 && br === 0) break
      semi++
    }
    const stmt = src.slice(i, semi).trim()
    i = semi + 1
    if (!stmt) continue
    for (const m of stmt.matchAll(/&\s*(\w+)\b/g)) env.set(m[1]!, TOP)
    if (/^return\b/.test(stmt)) {
      onReturn(stmt.slice(6).trim(), env)
      return true
    }
    if (stmt === 'discard') return true
    const decl = stmt.match(
      /^(?:let|var|const)\s+(\w+)(?:\s*:\s*[^=]+)?(?:\s*=\s*([\s\S]+))?$/,
    )
    if (decl) {
      const rhs = decl[2]
      const trimmed = rhs ? stripOuterParens(rhs) : ''
      const baseParam = inputRough ? inputRough.slice(0, -10) : ''
      const isUnit =
        baseParam.length > 0 &&
        (trimmed === `${baseParam}.normal` || trimmed === `${baseParam}.view`)
      if (isUnit) {
        env.set(`@unit:${decl[1]!}`, [-1, 1])
        env.set(decl[1]!, TOP)
      } else {
        env.delete(`@unit:${decl[1]!}`)
        const floorArg = trimmed.match(/^floor\(\s*(\w+)\s*\)$/)
        if (floorArg) env.set(`@floor:${decl[1]!}:${floorArg[1]!}`, [0, 1])
        env.set(
          decl[1]!,
          rhs
            ? evalWgslInterval(rhs, env, helpers, inputRough, inputRoughVal, unormTex)
            : TOP,
        )
      }
      continue
    }
    const assign = stmt.match(/^(\w+)\s*([+\-*/])?=(?!=)\s*([\s\S]+)$/)
    if (assign) {
      const name = assign[1]!
      env.delete(`@unit:${name}`)
      const op = assign[2]
      const rhs = evalWgslInterval(
        assign[3]!,
        env,
        helpers,
        inputRough,
        inputRoughVal,
        unormTex,
      )
      const cur = env.get(name) ?? TOP
      env.set(
        name,
        op === '+'
          ? ivAdd(cur, rhs)
          : op === '-'
            ? ivSub(cur, rhs)
            : op === '*'
              ? ivMul(cur, rhs)
              : op === '/'
                ? ivDiv(cur, rhs)
                : rhs,
      )
      continue
    }
    const inc = stmt.match(/^(\w+)\s*(?:\+\+|--)$/)
    if (inc) env.set(inc[1]!, TOP)
  }
}

function extractScalarHelpers(prefix: string, unormTex = false): Map<string, Interval> {
  const helpers = new Map<string, Interval>()
  const fnRe = /\bfn\s+(\w+)\s*\([^)]*\)\s*->\s*f32\s*\{/g
  let match: RegExpExecArray | null
  while ((match = fnRe.exec(prefix)) !== null) {
    const name = match[1]!
    const open = match.index + match[0].length - 1
    const close = findMatchingDelim(prefix, open, '{', '}')
    if (close < 0) continue
    let bound: Interval | undefined
    walkWgslBlock(
      prefix.slice(open + 1, close),
      new Map(),
      helpers,
      '',
      0,
      (expr, env) => {
        const val = evalWgslInterval(expr, env, helpers, '', 0, unormTex)
        bound = bound ? ivJoin(bound, val) : val
      },
      unormTex,
    )
    if (bound && (Number.isFinite(bound[0]) || Number.isFinite(bound[1])))
      helpers.set(name, bound)
    fnRe.lastIndex = close + 1
  }
  return helpers
}

function surfaceProfile(
  surface: TgpuFn | undefined,
  textures?: ReturnType<typeof materialTextures>,
  unormTex = false,
): SurfaceProfile {
  if (!surface) return passthroughSurfaceProfile
  const cache = unormTex ? surfaceProfilesUnorm : surfaceProfiles
  const cached = cache.get(surface)
  if (cached) return cached
  const code = textures?.config
    ? tgpu.resolve([surface], { names: 'random', config: textures.config })
    : hookSource(surface)
  const profile = analyzeSurface(stripWgslComments(code), unormTex)
  cache.set(surface, profile)
  return profile
}

export function surfacePreservesRoughness(surface: TgpuFn | undefined): boolean {
  return surfaceProfile(surface).preservesInput
}

export function surfaceMinRoughness(
  surface: TgpuFn | undefined,
  inputRoughness: number,
  textures?: ReturnType<typeof materialTextures>,
  unormTex = false,
): number {
  return surfaceProfile(surface, textures, unormTex).minRoughness(inputRoughness)
}

export function surfaceHasDerivatives(
  surface: TgpuFn | undefined,
  textures?: ReturnType<typeof materialTextures>,
): boolean {
  return surfaceProfile(surface, textures).hasDerivatives
}

export type LightProfile = {
  usesShadow: boolean
  shadowZero: boolean
  minFacing?: { value: number; op: '<=' | '<' }
}

const fallbackLightProfile: LightProfile = { usesShadow: true, shadowZero: false }
const lightProfiles = /* @__PURE__ */ new WeakMap<TgpuFn, LightProfile>()

export function analyzeLightHook(light: TgpuFn | undefined): LightProfile {
  if (!light) return fallbackLightProfile
  const cached = lightProfiles.get(light)
  if (cached) return cached
  const clean = stripWgslComments(hookSource(light))
  if (
    /\b(?:dpdx|dpdy|fwidth)(?:Coarse|Fine)?\s*\(|\btextureSample(?:Bias|Compare)?\s*\(/.test(
      clean,
    )
  ) {
    lightProfiles.set(light, fallbackLightProfile)
    return fallbackLightProfile
  }
  const profile = analyzeLight(clean)
  lightProfiles.set(light, profile)
  return profile
}

function analyzeLight(clean: string): LightProfile {
  const fnAt = clean.lastIndexOf('fn ')
  if (fnAt < 0) return fallbackLightProfile
  const header = clean
    .slice(fnAt)
    .match(
      /^fn\s+\w+\s*\(\s*(\w+)\s*:\s*\w+\s*\)\s*->\s*(?:vec3f|vec3\s*<\s*f32\s*>)\s*\{/,
    )
  if (!header) return fallbackLightProfile
  const param = header[1]!
  const bodyStart = fnAt + header[0].length
  const bodyEnd = clean.lastIndexOf('}')
  if (bodyEnd <= bodyStart) return fallbackLightProfile
  const body = clean.slice(bodyStart, bodyEnd)

  // assume shadow is read unless param only accesses other LightInput fields
  const nonShadowField = new RegExp(
    `\\b${param}\\s*\\.\\s*(?:albedo|normal|view|direction|color|roughness|metalness|world)\\b`,
    'g',
  )
  const usesShadow = new RegExp(`\\b${param}\\b`).test(body.replace(nonShadowField, ''))

  let shadowZero = false
  let minFacing: LightProfile['minFacing']
  const facingVars = new Set<string>()
  const dotRe = `(?:dot\\s*\\(\\s*${param}\\s*\\.\\s*normal\\s*,\\s*${param}\\s*\\.\\s*direction\\s*\\)|dot\\s*\\(\\s*${param}\\s*\\.\\s*direction\\s*,\\s*${param}\\s*\\.\\s*normal\\s*\\))`
  const zeroVecRe = `(?:vec3f|vec3\\s*<\\s*f32\\s*>|vec3)\\s*\\(\\s*0(?:\\.0*)?f?(?:\\s*,\\s*0(?:\\.0*)?f?\\s*,\\s*0(?:\\.0*)?f?)?\\s*\\)`
  const shadowGuardRe = new RegExp(
    `^if\\s*\\(\\s*${param}\\s*\\.\\s*shadow\\s*(?:<=|==)\\s*0(?:\\.0*)?f?\\s*\\)\\s*\\{\\s*return\\s+${zeroVecRe}\\s*;\\s*\\}`,
  )
  const facingLetRe = new RegExp(`^let\\s+(\\w+)(?:\\s*:\\s*f32)?\\s*=\\s*${dotRe}\\s*;`)
  const facingGuardRe = new RegExp(
    `^if\\s*\\(\\s*(\\w+|${dotRe})\\s*(<=|<)\\s*(-?(?:\\d+\\.?\\d*|\\.\\d+))f?\\s*\\)\\s*\\{\\s*return\\s+${zeroVecRe}\\s*;\\s*\\}`,
  )

  let pos = 0
  while (pos < body.length) {
    while (pos < body.length && /\s/.test(body[pos]!)) pos++
    if (pos >= body.length) break
    const rest = body.slice(pos)
    const sg = rest.match(shadowGuardRe)
    if (sg) {
      shadowZero = true
      pos += sg[0].length
      continue
    }
    const fl = rest.match(facingLetRe)
    if (fl) {
      facingVars.add(fl[1]!)
      pos += fl[0].length
      continue
    }
    const fg = rest.match(facingGuardRe)
    if (fg) {
      const lhs = fg[1]!
      const op: '<=' | '<' = fg[2] === '<' ? '<' : '<='
      const val = Number(fg[3])
      if (
        (facingVars.has(lhs) || lhs.startsWith('dot')) &&
        Number.isFinite(val) &&
        val > -1 &&
        val <= 0
      ) {
        if (
          !minFacing ||
          val > minFacing.value ||
          (val === minFacing.value && op === '<=')
        ) {
          minFacing = { value: val, op }
        }
        pos += fg[0].length
        continue
      }
    }
    break
  }

  return { usesShadow, shadowZero, ...(minFacing ? { minFacing } : {}) }
}

function analyzeSurface(clean: string, unormTex = false): SurfaceProfile {
  const hasDerivatives = wgslHasDerivatives(clean)
  const fallback = hasDerivatives
    ? fallbackSurfaceProfile
    : { ...fallbackSurfaceProfile, hasDerivatives: false }
  const fnAt = clean.lastIndexOf('fn ')
  if (fnAt < 0) return fallback
  const header = clean
    .slice(fnAt)
    .match(/^fn\s+\w+\s*\(\s*(\w+)\s*:\s*\w+\s*\)\s*->\s*(\w+)\s*\{/)
  if (!header) return fallback
  const [, param, retType] = header
  const bodyStart = fnAt + header[0].length
  const bodyEnd = clean.lastIndexOf('}')
  if (bodyEnd <= bodyStart) return fallback
  const body = clean.slice(bodyStart, bodyEnd)
  const helpers = extractScalarHelpers(clean.slice(0, fnAt), unormTex)
  const inputRough = `${param}.roughness`
  const inputMetal = `${param}.metalness`
  const inputOcc = `${param}.occlusion`

  let valid = true
  let sawReturn = false
  let zeroMetalness = true
  let preservesMetalness = true
  let unitOcclusion = true
  let preservesOcclusion = true
  const evaluate = (inputRoughVal: number, checkMeta: boolean): number => {
    let floor = 1
    let count = 0
    walkWgslBlock(
      body,
      new Map(),
      helpers,
      inputRough,
      inputRoughVal,
      (ret, env) => {
        count++
        const ctor = ret.match(/^(\w+)\s*\(([\s\S]*)\)$/)
        if (!ctor || ctor[1] !== retType) {
          valid = false
          floor = 0
          return
        }
        const args = splitTopLevelArgs(ctor[2]!)
        if (args.length !== 6) {
          valid = false
          floor = 0
          return
        }
        const roughIv = evalWgslInterval(
          args[2]!,
          env,
          helpers,
          inputRough,
          inputRoughVal,
          unormTex,
        )
        const lo = Number.isFinite(roughIv[0]) ? Math.max(0, Math.min(1, roughIv[0])) : 0
        if (lo < floor) floor = lo
        if (checkMeta) {
          const metalExpr = stripOuterParens(args[3]!)
          const metalLit = parseWgslNonNegFloat(metalExpr)
          if (metalLit !== 0) zeroMetalness = false
          if (metalExpr !== inputMetal && metalLit !== 0) preservesMetalness = false
          const occExpr = stripOuterParens(args[5]!)
          const occLit = parseWgslNonNegFloat(occExpr)
          if (occLit === undefined || occLit < 1) unitOcclusion = false
          if (occExpr !== inputOcc && (occLit === undefined || occLit < 1))
            preservesOcclusion = false
        }
      },
      unormTex,
    )
    if (checkMeta) sawReturn = count > 0
    return count > 0 && valid ? floor : 0
  }

  const at0 = evaluate(0, true)
  if (!sawReturn || !valid) return fallback
  const atHalf = evaluate(0.5, false)
  const at1 = evaluate(1, false)
  const preservesInput = at0 < 1 && atHalf >= 0.5 && at1 >= 1
  const memo = new Map<number, number>([
    [0, at0],
    [0.5, atHalf],
    [1, at1],
  ])
  return {
    minRoughness: (inputRoughness: number) => {
      const clamped = Math.max(0, Math.min(1, inputRoughness))
      const hit = memo.get(clamped)
      if (hit !== undefined) return hit
      const value = evaluate(clamped, false)
      if (memo.size < 32) memo.set(clamped, value)
      return value
    },
    preservesInput,
    zeroMetalness,
    preservesMetalness,
    unitOcclusion,
    preservesOcclusion,
    hasDerivatives,
  }
}

function materialAllUnormTextures(mat: Material): boolean {
  if (!mat.textures?.length) return true
  for (const binding of mat.textures) {
    const asset = textureStore.get(binding.texture)
    if (!asset || (asset.options.format && asset.options.format !== 'rgba8unorm'))
      return false
  }
  return true
}

function materialMinRoughness(
  mat: Material,
  textures?: ReturnType<typeof materialTextures>,
): number {
  if (mat.ormTexture) return 0
  if (!mat.surface) return mat.roughness
  if (!textures && (mat.textures?.length || mat.buffers?.length || mat.particles))
    return 0
  return surfaceMinRoughness(
    mat.surface,
    mat.roughness,
    textures,
    materialAllUnormTextures(mat),
  )
}

function materialNeedsProbeMirror(
  mat: Material,
  textures?: ReturnType<typeof materialTextures>,
): boolean {
  return (
    materialMinRoughness(mat, textures) < 0.62 ||
    (mat.clearcoat > 0 && mat.clearcoatRoughness < 0.62)
  )
}

function materialIsDielectric(
  mat: Material,
  textures?: ReturnType<typeof materialTextures>,
): boolean {
  if (
    mat.surface &&
    !textures &&
    (mat.textures?.length || mat.buffers?.length || mat.particles)
  )
    return false
  const profile = surfaceProfile(mat.surface, textures)
  if (profile.zeroMetalness) return true
  return profile.preservesMetalness && !(mat.metalness > 0) && !mat.ormTexture
}

function materialHasUnitOcclusion(
  mat: Material,
  textures?: ReturnType<typeof materialTextures>,
  group?: SurfaceGroup,
): boolean {
  if (
    mat.surface &&
    !textures &&
    (mat.textures?.length || mat.buffers?.length || mat.particles)
  )
    return false
  const inputUnit = !mat.ormTexture && !mat.gltf?.occlusion
  const check = (surface: TgpuFn | undefined) => {
    const profile = surfaceProfile(surface, textures)
    return profile.unitOcclusion || (inputUnit && profile.preservesOcclusion)
  }
  return group ? group.every(check) : check(mat.surface)
}

function materialMatteSpread(
  mat: Material,
  textures?: ReturnType<typeof materialTextures>,
): boolean {
  return !mat.clearcoat && materialMinRoughness(mat, textures) >= 0.9014
}

function materialFullRough(
  mat: Material,
  textures?: ReturnType<typeof materialTextures>,
): boolean {
  return !mat.clearcoat && materialMinRoughness(mat, textures) >= 1
}

export class SurfaceSlots extends WeakMap<Material, SurfaceSlot> {
  private readonly byLight = new Map<Material['light'], Map<string, SurfaceSlot>>()

  constructor(private readonly capacity: number) {
    super()
  }

  collect(ids: ReadonlySet<number>) {
    const assets = []
    // earlier batches already have immutable pipelines.
    const open = new Map<Material['light'], (SurfaceGroup | undefined)[]>()
    for (const id of ids) {
      if (recordOf(id)?.kind !== 'material') continue
      const asset = renderMaterial(id)
      if (!asset) continue
      assets.push({ id, asset })
      const mat = asset.value
      if (
        this.has(mat) ||
        mat.shading !== 'lit' ||
        mat.alpha !== 'opaque' ||
        !mat.depthWrite ||
        !mat.tonemapped ||
        mat.transmission > 0 ||
        mat.cameraMaterial ||
        mat.volume ||
        mat.liquid ||
        mat.ocean ||
        mat.decal ||
        mat.vertex ||
        mat.instances ||
        mat.particles ||
        needsTextures(mat)
      )
        continue
      // group surfaces before compiling so a draw can select any of them uniformly.
      // a custom light and its surface can share per-fragment state.
      let slots = this.byLight.get(mat.light)
      if (!slots) this.byLight.set(mat.light, (slots = new Map()))
      // separate discard-calling surfaces (TBDR early-Z/HSR), matte/spread tiers, and dielectrics
      const source = hookSource(mat.surface)
      const discards = /\bdiscard\s*;/.test(stripWgslComments(source))
      const matte = !materialNeedsProbeMirror(mat)
      const dielectric = materialIsDielectric(mat)
      const matteSpread = matte && materialMatteSpread(mat)
      const fullRough = matteSpread && materialFullRough(mat)
      const group =
        Number(mat.doubleSided) +
        (mat.clearcoat ? 2 : 0) +
        (discards ? 4 : 0) +
        (matte ? 8 : 0) +
        (dielectric ? 16 : 0) +
        (matteSpread ? 32 : 0) +
        (fullRough ? 64 : 0)
      const code = `${group}\0${source}`
      let slot = slots.get(code)
      if (!slot) {
        let groups = open.get(mat.light)
        if (!groups) open.set(mat.light, (groups = []))
        const surfaces = (groups[group] ??= [])
        slot = { group: surfaces, index: surfaces.length }
        surfaces.push(mat.surface ?? defaultSurfaceHook)
        if (surfaces.length === this.capacity) groups[group] = undefined
        slots.set(code, slot)
      }
      this.set(mat, slot)
    }
    return assets
  }
}

type RendererDeviceCache = {
  renderers: Set<Renderer>
  pooledMeshes: Map<number, MeshGpu>
  pooledTextures?: TextureUploads
  surfaces: SurfaceSlots
  shaderModules: Map<string, { id: number; module?: WeakRef<GPUShaderModule> }>
  lightProbes?: Promise<LightProbesGpu>
  sharedLayout: GPUBindGroupLayout
  batchLayout: GPUBindGroupLayout
  shadowLayout: GPUBindGroupLayout
  atlasTileReadLayout: GPUBindGroupLayout
  materialLayout: GPUPipelineLayout
  dirShadowLayout: GPUPipelineLayout
  atlasShadowLayout: GPUPipelineLayout
  clearLayout: GPUPipelineLayout
  reflectionSampler: GPUSampler
  shadowSampler: GPUSampler
  defaultAttrsBuffer: GPUBuffer
  liquidBindings: Map<string, GPUBindGroupLayout>
  texturedLayouts: Map<string, GPUBindGroupLayout>
  pipelineLayouts: Map<string, GPUPipelineLayout>
  pipelines: Map<string, GPURenderPipeline>
  pendingPipelines: Map<string, Promise<GPURenderPipeline>>
  compiling: Promise<GPURenderPipeline>[]
  coreBase?: Promise<CoreBasePipelines>
  coreMsaa: Map<string, Promise<CoreMsaaPipelines>>
  coreSky: Map<string, Promise<GPURenderPipeline>>
  reflectionSky: Map<GPUTextureFormat, Promise<GPURenderPipeline>>
  displayLayers: Map<GPUTextureFormat, Promise<GPURenderPipeline>>
}

const rendererDeviceCaches = new WeakMap<GPUDevice, RendererDeviceCache>()

function shadowLayoutEntries(): GPUBindGroupLayoutEntry[] {
  const fragment = GPUShaderStage.FRAGMENT
  return [
    {
      binding: 0,
      visibility: fragment,
      texture: { sampleType: 'depth', viewDimension: '2d-array' },
    },
    { binding: 1, visibility: fragment, sampler: { type: 'comparison' } },
    { binding: 2, visibility: fragment, texture: { sampleType: 'depth' } },
    {
      binding: 3,
      visibility: fragment | GPUShaderStage.VERTEX,
      buffer: { type: 'read-only-storage' },
    },
  ]
}

function getRendererDeviceCache(device: GPUDevice): RendererDeviceCache {
  const existing = rendererDeviceCaches.get(device)
  if (existing) return existing
  const both = GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT
  const sharedLayout = device.createBindGroupLayout({
    entries: [
      {
        binding: 0,
        visibility: both,
        buffer: {
          type: 'uniform',
          hasDynamicOffset: true,
          minBindingSize: frameFloatCount * 4,
        },
      },
      {
        binding: 1,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      },
      {
        binding: 3,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      },
      {
        binding: 4,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      },
      {
        binding: 5,
        visibility: GPUShaderStage.FRAGMENT,
        buffer: { type: 'read-only-storage' },
      },
      {
        binding: 6,
        visibility: GPUShaderStage.FRAGMENT,
        buffer: { type: 'read-only-storage' },
      },
      {
        binding: 7,
        visibility: GPUShaderStage.FRAGMENT,
        buffer: { type: 'read-only-storage' },
      },
    ],
  })
  const batchLayout = device.createBindGroupLayout({
    entries: [
      {
        binding: 0,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'uniform', hasDynamicOffset: true },
      },
      {
        binding: 1,
        visibility: both,
        buffer: { type: 'uniform' },
      },
    ],
  })
  const shadowLayout = device.createBindGroupLayout({ entries: shadowLayoutEntries() })
  const atlasTileReadLayout = device.createBindGroupLayout({
    entries: [
      {
        binding: 3,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      },
    ],
  })
  const materialLayout = device.createPipelineLayout({
    bindGroupLayouts: [sharedLayout, batchLayout, shadowLayout],
  })
  const dirShadowLayout = device.createPipelineLayout({
    bindGroupLayouts: [sharedLayout, batchLayout],
  })
  const atlasShadowLayout = device.createPipelineLayout({
    bindGroupLayouts: [sharedLayout, batchLayout, atlasTileReadLayout],
  })
  const clearLayout = device.createPipelineLayout({
    bindGroupLayouts: [sharedLayout],
  })
  const reflectionSampler = device.createSampler({
    minFilter: 'linear',
    magFilter: 'linear',
  })
  const shadowSampler = device.createSampler({
    compare: 'less',
    magFilter: 'linear',
    minFilter: 'linear',
  })
  const defaultAttrsBuffer = device.createBuffer({
    size: attributeStride * 65536,
    usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
  })
  const cache: RendererDeviceCache = {
    renderers: new Set(),
    pooledMeshes: new Map(),
    surfaces: new SurfaceSlots(surfacesPerProgram(device)),
    shaderModules: new Map(),
    sharedLayout,
    batchLayout,
    shadowLayout,
    atlasTileReadLayout,
    materialLayout,
    dirShadowLayout,
    atlasShadowLayout,
    clearLayout,
    reflectionSampler,
    shadowSampler,
    defaultAttrsBuffer,
    liquidBindings: new Map(),
    texturedLayouts: new Map(),
    pipelineLayouts: new Map(),
    pipelines: new Map(),
    pendingPipelines: new Map(),
    compiling: [],
    coreMsaa: new Map(),
    coreSky: new Map(),
    reflectionSky: new Map(),
    displayLayers: new Map(),
  }
  const unsubscribe = onAssetEvict(({ kind, id }) => {
    if (kind === 'mesh') evictMesh(cache.pooledMeshes, id, defaultAttrsBuffer)
  })
  void device.lost.then((info) => {
    unsubscribe()
    cache.pooledMeshes.clear()
    cache.pooledTextures?.dispose()
    if (info.reason === 'destroyed') return
    for (const renderer of cache.renderers)
      renderer.onError(new Error(`WebGPU device lost: ${info.message}`))
  })
  rendererDeviceCaches.set(device, cache)
  return cache
}

type ShaderOptions = {
  pass?: 'motion' | 'shadow' | 'survey'
  reflectionBound?: boolean
  reflect?: boolean
  multisampled?: boolean
  maps?: ReturnType<typeof materialTextures>
  skin?: SkinGpu
  liquidShade?: string
  environment?: string
  areaLight?: string
  survey?: string
  ssr?: string
  probeMirror?: boolean
  dielectric?: boolean
  unitOcclusion?: boolean
  matteSpread?: boolean
  fullRough?: boolean
  localShadows?: boolean
  multiProbeVolumes?: boolean
  dirShadowMask?: number
  dirShadowCascades?: number
  display?: boolean
  surfaces?: SurfaceGroup
}

function moduleCode(
  material: Partial<Material>,
  {
    pass,
    reflectionBound = false,
    reflect = false,
    multisampled = true,
    maps,
    skin,
    liquidShade = '',
    environment,
    areaLight,
    survey = '',
    ssr,
    probeMirror = true,
    dielectric = false,
    unitOcclusion = false,
    matteSpread = false,
    fullRough = false,
    localShadows = true,
    multiProbeVolumes = true,
    dirShadowMask = 7,
    dirShadowCascades = 4,
    display = false,
    surfaces = [],
  }: ShaderOptions = {},
) {
  // depth and velocity depend on placement and the mask. surface finishes share those pipelines.
  if (pass === 'motion' || pass === 'shadow') {
    const { vertex, particles, instances } = material
    material = {
      vertex,
      particles,
      instances,
      alpha: pass === 'shadow' && material.alpha === 'mask' ? 'mask' : undefined,
    }
  } else if (pass === 'survey') {
    // probe survey only evaluates surface color/normal/emissive, so lighting and blend variants share one pipeline.
    const { vertex, particles, instances, surface, shading } = material
    material = {
      vertex,
      particles,
      instances,
      surface,
      shading,
      alpha: material.alpha === 'mask' ? 'mask' : undefined,
    }
  }
  const ocean = Boolean(material.ocean)
  const decal = Boolean(material.decal)
  const liquid = Boolean(material.liquid) || (material.transmission ?? 0) > 0 || decal
  // materialTextures puts an emitter's particles last
  const particles = material.particles && maps ? maps.maps.length - 1 : -1
  const placement =
    particles < 0
      ? undefined
      : `particle = data${particles}[instance];${material.particles?.placement}`
  const surface = surfaces[0] ?? material.surface
  const others = surfaces
    .slice(1)
    .map((hook, i) => ({ hook, name: i ? `surface${i + 2}` : 'secondSurface' }))
  const depthOnlyShadow = pass === 'shadow' && material.alpha !== 'mask'
  const positionOnly = Boolean(
    pass &&
    (pass === 'motion' || depthOnlyShadow) &&
    !material.vertex &&
    !material.particles &&
    !skin,
  )
  const includeShadows = pass === 'shadow' || (!pass && !material.shading)
  const includeMask =
    (pass === 'shadow' && material.alpha === 'mask') || (!pass && !material.shading)
  const geometry = /* wgsl */ `
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${material.alpha === 'mask'};
const reflectionPass: bool = ${reflect};
const generatedBatch: bool = ${Boolean(material.instances || material.particles)};
const vertexHook: bool = ${Boolean(material.vertex)};
const volumeOutput: bool = ${Boolean(material.volume)};
const decalOutput: bool = ${Boolean(material.decal)};
${geometryShader(material, particles < 0 ? undefined : `Element${particles}`, skin, pass)}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${skin ? 'let local = skinVertex(in, instance);' : ''}
  ${
    (skin && placement
      ? placement
          .replaceAll('in.position', 'local.position')
          .replaceAll('in.normal', 'local.normal')
      : placement) ??
    (material.instances
      ? positionOnly
        ? `
  let m = instancePlacement(${material.instances.levels ? 'in.slot' : 'instance'});
  return place((m * vec4f(in.position, 1.0)).xyz, vec3f(0.0, 1.0, 0.0), instance);
`
        : `
  let m = instancePlacement(${material.instances.levels ? 'in.slot' : 'instance'});
  let a = m[0].xyz;
  let b = m[1].xyz;
  let c = m[2].xyz;
  let cofactors = mat3x3f(cross(b, c), cross(c, a), cross(a, b));
  let normal = normalize(cofactors * ${skin ? 'local.normal' : 'in.normal'} * sign(dot(a, cofactors[0])));
  var placed = place((m * vec4f(${skin ? 'local.position' : 'in.position'}, 1.0)).xyz, normal, instance);
  if (vertexHook || decalOutput) {
    placed.local = ${skin ? 'local.position' : 'in.position'};
    placed.transform = placed.transform * m;
  }
  return placed;
`
      : positionOnly
        ? 'return place(in.position, vec3f(0.0, 1.0, 0.0), instance);'
        : `return place(${skin ? 'local.position, local.normal' : 'in.position, in.normal'}, instance);`)
  }
}
${maps?.declarations ?? ''}
${
  positionOnly
    ? ''
    : `fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${
    material.vertex
      ? 'userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))'
      : 'VertexOutput(placed.world, placed.normal, in.custom)'
  };
}`
}
${
  includeShadows
    ? `fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${material.vertex ? 'materialVertex(in, placed, instanceCustom(placed.entity)).world' : 'placed.world'};
}`
    : ''
}
${
  includeMask
    ? `@fragment fn shadowMask(in: ShadowVertex) {
  if (${maps?.alpha ?? 'in.alpha'} < matUniform.emissive.w) { discard; }
}`
    : ''
}
${pass === 'shadow' ? '' : (ocean && reflectionBound && spectralSurface) || 'fn spectralDisplace(world: vec3f) -> vec3f { return world; }'}
`
  const lit =
    material.shading !== 'unlit' || material.cameraMaterial || (liquid && !decal)
  const camera = material.cameraMaterial
  const skipZeroAlpha =
    (material.alpha === 'blend' || material.alpha === 'premultiplied') &&
    !liquid &&
    !material.depthWrite
  const litEarlyDiscard = !ocean && !hookHasDerivatives(material.light)
  const fragments = pass
    ? ''
    : camera?.format && !camera.code
      ? dataShader(camera.format, material.shading === 'lit')
      : /* wgsl */ `
${lit ? lightingShader(material, environment, areaLight, ssr, litEarlyDiscard, probeMirror, dielectric, unitOcclusion, matteSpread, fullRough, localShadows, multiProbeVolumes, skipZeroAlpha, dirShadowMask, dirShadowCascades) : ''}
${surfaceShader(material.decal, material.shading !== 'lit', !ocean, Boolean(material.volume), skipZeroAlpha, material.alpha === 'multiply')}
${!material.shading || ocean ? skyShader(environment) : ''}
fn blendColor(color: vec4f) -> vec4f {
  ${
    display
      ? `// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`
      : `let rgb = clamp(color.rgb, vec3f(0.0), vec3f(${maxHdr}.0));`
  }
  return ${material.alpha === 'premultiplied' ? 'vec4f(rgb * color.a, color.a)' : 'vec4f(rgb, color.a)'};
}
${reflectionBound ? planarReflectionWGSL : ''}
${reflectionBound && (liquid || material.reads) ? liquidBindingsWGSL(multisampled) : ''}
${reflectionBound && material.reads ? sceneReadsWGSL : ''}
${reflectionBound && liquid && !decal ? (ocean ? oceanShadeWGSL : material.liquid ? liquidShade : transmissionShadeWGSL) : ordinaryShadeWGSL}
`
  const evalSurfaceCode = /* wgsl */ `
${maps?.normalFunction ?? ''}
fn evalSurface(in: VertexOut, n: vec3f, view: vec3f, screen: vec2f) -> Surface {
  ${maps?.orm ?? 'let orm = vec3f(1.0);'}
  let input = SurfaceInput(
    ${maps?.color ?? 'in.color'}, in.world, in.local, ${maps?.normal ?? 'n'}, n, view, in.uv, in.custom,
    frame.camera.w, matUniform.pbr.x * orm.g, matUniform.pbr.y * orm.b,
    screen, in.instanceCustom, ${maps?.emission ?? 'matUniform.emissive.rgb'}, ${maps?.occlusion ?? '1.0'}
  );
  ${others.map(({ name }, i) => `if (matUniform.pbr.z == ${i + 1}.0) { return ${name}(input); }`).join('\n  ')}
  return userSurface(input);
}
`
  const template =
    pass === 'survey'
      ? /* wgsl */ `
${geometry}
${evalSurfaceCode}
${survey}
`
      : pass
        ? geometry
        : /* wgsl */ `
${geometry}
${fragments}
${evalSurfaceCode}
`
  // everything resolve reads besides the template, compared by identity
  const inputs = [
    material.vertex,
    material.instances?.place,
    material.volume,
    material.liquid,
    material.ocean,
    surface,
    material.light,
    ...(maps?.maps.flatMap((map): unknown[] =>
      map.kind === 'buffer' ? [map.data.data] : [map.slot?.texture, map.slot?.sampler],
    ) ?? []),
    ...others.map(({ hook }) => hook),
  ]
  const entries = resolvedModules.get(template) ?? []
  const hit = entries.find(({ keys }) => keys.every((key, i) => key === inputs[i]))
  if (hit) return hit.code
  const externals = {
    ...maps?.externals,
    Surface,
    SurfaceInput,
    LightInput,
    VertexInput,
    VertexOutput,
    ...(material.vertex && { userVertex: material.vertex }),
    ...(material.instances && { instancePlacement: material.instances.place }),
    volumeScatter: material.volume ?? identityHooks.volume,
    liquidSurface: material.liquid ?? identityHooks.liquid,
    oceanShoal: material.ocean ?? identityHooks.ocean,
    userSurface: surface ?? defaultSurfaceHook,
    ...Object.fromEntries(others.map(({ hook, name }) => [name, hook])),
    ...(material.light && { userLight: material.light }),
  }
  // perf: looking up every identifier took 2.4 s on iPhone. scan for our
  // generated ASCII names in source order, then check typegpu's Unicode
  // boundaries only at those offsets (247 ms down to 29 ms).
  const names = Object.keys(externals).join('|')
  const refs = new RegExp(String.raw`\b(?:${names})\b`, 'g')
  // perf: a literal expands to 20 KiB of Unicode ranges in the preview bundle.
  const globalName = new RegExp(
    String.raw`(?<![\p{XID_Continue}$.])\w+(?![\p{XID_Continue}$])`,
    'uy',
  )
  const matches = [...template.matchAll(refs)].filter(({ index }) => {
    globalName.lastIndex = index
    return globalName.test(template)
  })
  let code = template
  if (matches.length) {
    // NUL cannot occur in WGSL. it separates declarations from substitutions.
    const parts = tgpu
      .resolve({
        names: 'random',
        config: maps?.config,
        externals,
        template: '\0' + matches.map((m) => m[0]).join('\0'),
      })
      .split('\0')
    code = parts[0]!
    let start = 0
    for (const [i, match] of matches.entries()) {
      code += template.slice(start, match.index) + parts[i + 1]
      start = match.index + match[0].length
    }
    code += template.slice(start)
  }
  if (!pass)
    for (const [read, name] of [
      ['sceneDepth', 'distanceBehind'],
      ['sceneDepth', 'sampleSceneDepth'],
      ['sceneColor', 'sampleSceneColor'],
    ] as const)
      if (!material.reads?.[read] && new RegExp(`\\b${name}`).test(code))
        throw new Error(`Scene.${name} needs reads: { ${read}: true } on Scene.material`)
  entries.push({ keys: inputs, code })
  resolvedModules.set(template, entries)
  return code
}

function blendForAlpha(alpha: AlphaMode): GPUBlendState | undefined {
  switch (alpha) {
    case 'opaque':
    case 'mask':
      return undefined
    case 'blend':
      return {
        color: { srcFactor: 'src-alpha', dstFactor: 'one-minus-src-alpha' },
        alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' },
      }
    case 'premultiplied':
      return {
        color: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' },
        alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' },
      }
    case 'add':
      return {
        color: { srcFactor: 'src-alpha', dstFactor: 'one' },
        alpha: { srcFactor: 'zero', dstFactor: 'one' },
      }
    case 'multiply':
      return {
        color: { srcFactor: 'dst', dstFactor: 'one-minus-src-alpha' },
        alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' },
      }
  }
}

const vertexBuffersLayout: GPUVertexBufferLayout[] = [
  {
    arrayStride: 36,
    attributes: [
      { shaderLocation: 0, offset: 0, format: 'float32x3' },
      { shaderLocation: 1, offset: 12, format: 'float32x3' },
      { shaderLocation: 2, offset: 24, format: 'float32x3' },
    ],
  },
  {
    arrayStride: attributeStride,
    attributes: [
      { shaderLocation: 3, offset: 0, format: 'float32x2' },
      { shaderLocation: 4, offset: 8, format: 'float32x4' },
      { shaderLocation: 5, offset: 24, format: 'float32x2' },
      { shaderLocation: 6, offset: 32, format: 'float32' },
    ],
  },
]

const positionOnlyBufferLayout: GPUVertexBufferLayout = {
  arrayStride: 36,
  attributes: [{ shaderLocation: 0, offset: 0, format: 'float32x3' }],
}

const emptyAttrsBufferLayout: GPUVertexBufferLayout = {
  arrayStride: attributeStride,
  attributes: [],
}

// the instances one level of a mesh draws
const slotLayout: GPUVertexBufferLayout = {
  arrayStride: 4,
  stepMode: 'instance',
  attributes: [{ shaderLocation: 9, offset: 0, format: 'uint32' }],
}

function positionBuffers(levels: boolean): GPUVertexBufferLayout[] {
  return levels
    ? [positionOnlyBufferLayout, emptyAttrsBufferLayout, slotLayout]
    : [positionOnlyBufferLayout]
}

function shadowDescriptor(
  module: GPUShaderModule,
  layout: GPUPipelineLayout,
  layer: number,
  mask = false,
  buffers: GPUVertexState['buffers'] = mask
    ? vertexBuffersLayout
    : [positionOnlyBufferLayout],
): GPURenderPipelineDescriptor {
  return {
    layout,
    vertex: {
      module,
      entryPoint: layer === 4 ? 'atlasShadowMain' : 'shadowMain',
      buffers,
      constants: layer === 4 ? undefined : { shadowLayer: layer },
    },
    fragment: mask ? { module, entryPoint: 'shadowMask', targets: [] } : undefined,
    primitive: { topology: 'triangle-list', cullMode: 'none' },
    depthStencil: {
      format: layer === 4 ? 'depth32float' : 'depth16unorm',
      depthWriteEnabled: true,
      depthCompare: 'less',
      depthBias: 2,
      depthBiasSlopeScale: 2,
    },
  }
}

function packMesh(mesh: MeshGeometry) {
  const { indices, vertices } = mesh
  // perf: trim unused rows during the index width scan. uploads fell by
  // 0.98 MB in one phone scene and 4 MB across its full 209-model library.
  let count = 0
  for (let i = 0; i < indices.length; i++) {
    const index = indices[i]!
    if (index > 0xffff) return mesh
    if (index >= count) count = index + 1
  }
  // writeBuffer takes whole words even when the triangle count is odd.
  const packed = new Uint16Array(indices.length + (indices.length % 2))
  packed.set(indices)
  return {
    indices: packed,
    vertices: count * 9 < vertices.length ? vertices.subarray(0, count * 9) : vertices,
  }
}

type MeshGpu = {
  vertices: GPUBuffer
  attrs: GPUBuffer
  indices: GPUBuffer
  index16: boolean
  count: number
  radius: number
  skin?: GPUBuffer
  version: number
}

function destroyMesh(mesh: MeshGpu, defaultAttrs: GPUBuffer) {
  mesh.vertices.destroy()
  if (mesh.attrs !== defaultAttrs) mesh.attrs.destroy()
  mesh.indices.destroy()
  mesh.skin?.destroy()
}

function evictMesh(meshes: Map<number, MeshGpu>, id: number, defaultAttrs: GPUBuffer) {
  const mesh = meshes.get(id)
  if (!mesh) return
  destroyMesh(mesh, defaultAttrs)
  meshes.delete(id)
}

type PipelineRequest = {
  cached: GPURenderPipeline | undefined
  compile: () => Promise<GPURenderPipeline>
}

type MaterialPipelines<T> = [
  scene: T,
  reflection: T | undefined,
  motion: T | undefined,
  display: T | undefined,
  survey: T | undefined,
  ...shadows: T[],
]

const materialUniformScratch = new Float32Array(28)

type MaterialGpu = {
  version: number
  features: number
  uniform: GPUBuffer
  scenePipeline: GPURenderPipeline
  reflectionPipeline?: GPURenderPipeline
  motion?: GPURenderPipeline
  displayPipeline?: GPURenderPipeline
  survey?: GPURenderPipeline
  shadowVariants: GPURenderPipeline[]
  layout?: GPUBindGroupLayout
  maps?: MaterialMap[]
  skin?: {
    scene: GPURenderPipeline
    reflection?: GPURenderPipeline
    motion?: GPURenderPipeline
    display?: GPURenderPipeline
    survey?: GPURenderPipeline
    shadows: GPURenderPipeline[]
    layout: GPUBindGroupLayout
  }
  alpha: AlphaMode
  liquid: boolean
  ocean: boolean
  ssr: boolean
  sort: number
}

type TextureTools = {
  uploads: TextureUploads
  materialTextures: typeof materialTextures
  materialLayoutEntries: typeof materialLayoutEntries
}

type RenderMaterial = NonNullable<ReturnType<typeof renderMaterial>>

function releaseVariants<K>(variants?: Map<K, number>, used?: ReadonlySet<number>) {
  if (!variants) return
  for (const [key, id] of variants) {
    if (used?.has(id)) continue
    variants.delete(key)
    release(id)
  }
}

function hasStandardMaps(mat: Material) {
  return Boolean(
    mat.colorTexture ||
    mat.ormTexture ||
    mat.normalTexture ||
    mat.detailNormalTexture ||
    mat.emissiveTexture ||
    mat.gltf?.occlusion,
  )
}

function needsTextures(mat: Material) {
  return (
    hasStandardMaps(mat) || mat.textures?.length || mat.buffers?.length || mat.particles
  )
}

export const asError = (error: unknown) =>
  error instanceof Error ? error : new Error(String(error))

const loadSceneLights = () =>
  import('./sceneLights').then(({ sceneLights }) => sceneLights(lightingWGSL))

export class Renderer {
  private readonly deviceCache: RendererDeviceCache
  private readonly sharedLayout: GPUBindGroupLayout
  private readonly batchLayout: GPUBindGroupLayout
  private readonly shadowLayout: GPUBindGroupLayout
  private readonly atlasTileReadLayout: GPUBindGroupLayout
  private readonly materialLayout: GPUPipelineLayout
  private readonly liquidBindings: GPUBindGroupLayout
  private readonly reflectionSampler: GPUSampler
  private readonly shadowSampler: GPUSampler
  private readonly frameBuffer: GPUBuffer
  private readonly defaultAttrsBuffer: GPUBuffer
  private clusterPipeline!: GPUComputePipeline
  private readonly clusterParamsBuffer: GPUBuffer
  private readonly clusterCountsBuffer: GPUBuffer
  private clusterIndicesBuffer: GPUBuffer

  private batchBuffer: GPUBuffer
  private maxBatches = 256
  private readonly texturedLayouts: Map<string, GPUBindGroupLayout>
  private readonly pipelines: Map<string, GPURenderPipeline>
  private readonly pendingPipelines: Map<string, Promise<GPURenderPipeline>>
  private readonly pendingMaterials = new Map<string, Promise<void>>()
  private textures?: TextureTools
  private loadingTextures?: Promise<void>
  private skinGpu?: SkinGpu
  private loadingSkinGpu?: Promise<void>
  private disposed = false
  private displayLayer?: GPURenderPipeline
  private loadingDisplayLayer?: Promise<void>
  private reflectionsEnabled = false
  private loadingReflectionSky?: Promise<void>
  private loads = 0
  /** @internal the View's error handler: device loss and failed lazy GPU features */
  onError = (error: Error) => console.error('one/game renderer failed', error)

  /** @internal lazy GPU features still loading; the View's onReady waits for none */
  get loading() {
    return this.loads > 0
  }

  // a lazy GPU feature: redraw `touched` when it lands, report it if it fails
  private load(work: Promise<unknown> | undefined, touched: number) {
    this.loads++
    void Promise.resolve(work)
      .then(
        () => {
          if (!this.disposed) touchAsset(touched)
        },
        (error: unknown) => {
          if (!this.disposed) this.onError(asError(error))
        },
      )
      .finally(() => this.loads--)
  }

  private readonly surveys = new Map<number, () => Promise<void>>()
  private probesReady = false

  /** @internal the View calls this once its scene is ready or an asset has failed */
  compileSurveys() {
    this.load(this.buildSurveys(), standard)
  }

  // perf: a material's light probe survey draws nothing on screen, yet built beside the
  // material it held a first race in Safari back by 13 of its 41 s. a few build at a time,
  // and only while no material waits. the probes start when all of them exist.
  private async buildSurveys() {
    while (this.surveys.size && !this.disposed) {
      if (this.pendingMaterials.size) {
        await Promise.allSettled(this.pendingMaterials.values())
        continue
      }
      const next = [...this.surveys].slice(0, 4)
      for (const [id] of next) this.surveys.delete(id)
      await Promise.all(next.map(([, compile]) => compile()))
    }
    this.probesReady = true
  }

  private shadowPipelines: GPURenderPipeline[] = []
  private atlasShadowPipeline!: GPURenderPipeline
  private atlasClearPipeline!: GPURenderPipeline
  private clearPipelines!: [GPURenderPipeline, GPURenderPipeline]
  private skyPipeline!: GPURenderPipeline
  private reflectionSky?: GPURenderPipeline

  private post!: PostStack
  private loadingPost?: Promise<void>
  private ocean?: OceanWaves
  private loadingOcean?: Promise<void>
  private oceanSurface?: ReturnType<typeof createOceanSurface>
  private backing?: ReturnType<PostStack['createTargets']>
  private outputs?: RenderTargetGpu
  private loadingOutputs?: Promise<void>
  private needsOutputs = false
  private readonly depthOverlays: Partial<
    Record<
      'ao' | 'volumetricFog',
      Awaited<ReturnType<typeof ambientOcclusionGpu | typeof volumetricFogGpu>>
    >
  > = {}
  private readonly loadingDepthOverlays: Partial<
    Record<keyof Renderer['depthOverlays'], Promise<void>>
  > = {}
  private liquidShade?: string
  private loadingLiquidShade?: Promise<void>
  private effects?: EffectGpu
  private computes?: ComputeGpu
  private cameraMaterials?: CameraMaterials
  private instanceLevels?: InstanceLevels
  private loadingLevels?: Promise<void>
  private lightProbes?: LightProbesGpu
  private occlusion?: Awaited<ReturnType<typeof occlusionGpu>>
  private loadingLightProbes?: Promise<void>
  private loadingCameraMaterials?: Promise<void>
  private loadingComputes?: Promise<void>
  private loadingEffects?: Promise<void>
  private readonly loadingLens: Partial<
    Record<'depthOfField' | 'motionBlur', Promise<void>>
  > = {}
  private environment?: {
    gpu: EnvironmentGpu
    sky: GPURenderPipeline
    reflectionSky?: GPURenderPipeline
  }
  private loadingEnvironment?: Promise<void>
  private areaLight?: string
  private loadingAreaLights?: Promise<void>
  private ssr?: { gpu: SsrGpu; wgsl: string }
  private loadingSsr?: Promise<void>
  private ssrRoughnessCeiling = 0
  private ssrCeilingRevision = 0
  private localShadows = false
  private multiProbeVolumes = false
  private dirShadowMask = 0
  private dirShadowCascades = 0
  private readonly effectIds = new Set<number>()
  private readonly computeIds = new Set<number>()
  private readonly countBufferIds = new Set<number>()
  private size: [number, number] = [0, 0]
  private stretched = false
  private msaaCount: 1 | 4

  private readonly nativeAssetIds = new Set([standard])
  private assetsChanged = false
  private readonly lutIds = new Set<number>()
  private readonly meshBuffers = new Map<number, MeshGpu>()
  private readonly materialGpus = new Map<number, MaterialGpu>()
  private readonly unsubEvict: () => void
  private readonly unsubAsset: () => void
  private quality: ResolvedQuality
  /** what the world used of the later components when this was made, and what it did not */
  readonly laterComponents: typeof laterComponents
  readonly unusedComponents: (
    | (typeof laterComponents)[number]
    | (typeof optionalLighting)[number]
  )[]

  static async requestDevice() {
    if (!navigator.gpu) throw new Error('WebGPU is not available in this browser')
    const device = await gpuDevice(navigator.gpu)
    if (!device) throw new Error('No WebGPU adapter is available')
    compilePipelinesInWorkers(device)
    return device
  }

  static async create(
    world: World,
    device: GPUDevice,
    qualityInput?: Quality,
  ): Promise<Renderer> {
    const format = navigator.gpu.getPreferredCanvasFormat()
    const q = resolveQuality(qualityInput)
    let opaque =
      world.count(Camera) > 0 ||
      world.count(PerspectiveCamera) > 0 ||
      world.count(OrthographicCamera) > 0
    if (opaque) {
      for (const row of world.query(Camera)) {
        const cam = row.get(Camera)
        if (cam.clear === 'color' && cam.clearColor.w < 1) {
          opaque = false
          break
        }
      }
    }
    const sceneFormat = resolveHdrFormat(device, opaque)
    const renderer = new Renderer(device, q, format, sceneFormat, world)
    renderer.deviceCache.renderers.add(renderer)
    try {
      world.forEachReferencedAsset((id) => renderer.requestAsset(id))
      renderer.reflectionsEnabled = world.count(PlanarReflection) > 0
      for (const row of world.query(ColorGrade)) {
        const { lut } = row.get(ColorGrade)
        if (lut) renderer.lutIds.add(lut)
      }
      const needsDisplayLayer = Array.from(renderer.nativeAssetIds).some(
        (id) =>
          recordOf(id)?.kind === 'material' &&
          renderMaterial(id)?.value.tonemapped === false,
      )
      const lighting = Promise.all([
        (world.count(Skybox) ||
          world.count(Atmosphere) ||
          world.count(ReflectionProbe)) &&
          renderer.loadEnvironment(),
        world.count(LightProbes) && renderer.loadLightProbes(),
        world.count(AreaLight) && renderer.loadAreaLights(),
        world.count(ScreenSpaceReflections) && renderer.loadSsr(),
      ])
      renderer.loadingPost = PostStack.create(device, format, sceneFormat).then(
        (stack) => {
          if (renderer.disposed) return stack.dispose()
          renderer.post = stack
        },
      )
      // only these add a motion pass to the material pipelines.
      const motion =
        q.antialias === 'taa'
          ? renderer.loadTemporal()
          : world.count(MotionBlur) && renderer.loadLens('motionBlur')
      await Promise.all([
        renderer.loadingPost,
        renderer.needsOutputs && renderer.loadOutputs(),
        renderer.effectIds.size && renderer.loadEffects(),
        (renderer.computeIds.size || renderer.countBufferIds.size) &&
          renderer.loadComputes(),
        world.count(DepthOfField) && renderer.loadLens('depthOfField'),
        lighting.then(() => renderer.prepareCorePipelines()),
        Promise.all([lighting, motion]).then(() => renderer.prepareMaterials()),
        needsDisplayLayer && renderer.loadDisplayLayer(),
        renderer.lutIds.size && renderer.loadTextures(),
        world.count(AmbientOcclusion) && renderer.loadDepthOverlay('ao'),
        world.count(VolumetricFog) && renderer.loadDepthOverlay('volumetricFog'),
      ])
      return renderer
    } catch (error) {
      renderer.dispose()
      throw error
    }
  }

  private constructor(
    private readonly device: GPUDevice,
    q: ResolvedQuality,
    private readonly outputFormat: GPUTextureFormat,
    private readonly sceneFormat: GPUTextureFormat,
    private readonly world: World,
  ) {
    this.quality = q
    this.msaaCount = q.msaa
    this.localShadows = this.hasLocalLightShadow()
    this.multiProbeVolumes = world.count(LightProbes) > 1
    this.syncDirectionalShadowFeatures()
    const used = laterComponents.findLastIndex((component) => world.count(component)) + 1
    this.laterComponents = laterComponents.slice(0, used)
    this.unusedComponents = [
      ...laterComponents.slice(used),
      ...optionalLighting.filter((component) => !world.count(component)),
    ]

    const cache = getRendererDeviceCache(device)
    this.deviceCache = cache
    this.sharedLayout = cache.sharedLayout
    this.batchLayout = cache.batchLayout
    this.shadowLayout = cache.shadowLayout
    this.atlasTileReadLayout = cache.atlasTileReadLayout
    this.materialLayout = cache.materialLayout
    this.reflectionSampler = cache.reflectionSampler
    this.shadowSampler = cache.shadowSampler
    this.defaultAttrsBuffer = cache.defaultAttrsBuffer
    this.texturedLayouts = cache.texturedLayouts
    this.pipelines = cache.pipelines
    this.pendingPipelines = cache.pendingPipelines
    this.liquidBindings = this.createLiquidBindings(false)

    this.frameBuffer = device.createBuffer({
      size: frameStride * maxFrameSlots,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    })

    this.batchBuffer = device.createBuffer({
      size: this.maxBatches * batchStride,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    })

    this.clusterParamsBuffer = device.createBuffer({
      size: 112,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    })
    this.clusterCountsBuffer = device.createBuffer({
      size: CLUSTER_COUNT * 4,
      usage: GPUBufferUsage.STORAGE,
    })
    this.clusterIndicesBuffer = device.createBuffer({
      size: CLUSTER_COUNT * q.lightsPerCluster * 4,
      usage: GPUBufferUsage.STORAGE,
    })
    this.unsubAsset = watchAssetReferences(world, (id) => {
      if (!this.requestAsset(id)) return
      this.assetsChanged = true
      world.requestRender()
    })
    this.unsubEvict = onAssetEvict((rec) => {
      // exporting a cached id would start its loader again after eviction.
      this.nativeAssetIds.delete(rec.id)
      if (rec.kind === 'texture') {
        this.lutIds.delete(rec.id)
        this.environment?.gpu.textureIds.delete(rec.id)
      } else if (rec.kind === 'renderTarget') {
        this.outputs?.evict(rec.id)
      } else if (rec.kind === 'compute') {
        this.computes?.evict(rec.id)
        this.computeIds.delete(rec.id)
      } else if (rec.kind === 'buffer') {
        this.countBufferIds.delete(rec.id)
      } else if (rec.kind === 'effect') {
        this.effects?.evict(rec.id)
        this.effectIds.delete(rec.id)
      } else if (rec.kind === 'mesh') {
        evictMesh(this.meshBuffers, rec.id, this.defaultAttrsBuffer)
      } else if (rec.kind === 'material') {
        const gpu = this.materialGpus.get(rec.id)
        if (gpu) {
          gpu.uniform.destroy()
          this.materialGpus.delete(rec.id)
        }
      }
    })
  }

  private shadowEntries(): GPUBindGroupLayoutEntry[] {
    return shadowLayoutEntries()
  }

  private pipelineLayout(bindGroupLayouts: GPUBindGroupLayout[]): GPUPipelineLayout {
    const key = bindGroupLayouts.map(layoutId).join(':')
    let layout = this.deviceCache.pipelineLayouts.get(key)
    if (!layout) {
      layout = this.device.createPipelineLayout({ bindGroupLayouts })
      this.deviceCache.pipelineLayouts.set(key, layout)
    }
    return layout
  }

  private createLiquidBindings(ocean: boolean) {
    const key = ocean ? '1' : '0'
    let layout = this.deviceCache.liquidBindings.get(key)
    if (layout) return layout
    const fragment = GPUShaderStage.FRAGMENT
    const both = GPUShaderStage.VERTEX | fragment
    const entries: GPUBindGroupLayoutEntry[] = [
      { binding: 0, visibility: fragment, texture: { sampleType: 'float' } },
      { binding: 1, visibility: fragment, sampler: { type: 'filtering' } },
      { binding: 2, visibility: fragment, texture: { sampleType: 'float' } },
      {
        binding: 3,
        visibility: fragment,
        texture: { sampleType: 'depth', multisampled: false },
      },
    ]
    if (ocean)
      entries.push(
        {
          binding: 4,
          visibility: both,
          texture: { sampleType: 'float', viewDimension: '2d-array' },
        },
        {
          binding: 5,
          visibility: fragment,
          texture: { sampleType: 'float', viewDimension: '2d-array' },
        },
        { binding: 6, visibility: both, sampler: { type: 'filtering' } },
      )
    layout = this.device.createBindGroupLayout({ entries })
    this.deviceCache.liquidBindings.set(key, layout)
    return layout
  }

  private createBatchLayout(maps: MaterialMap[], skin?: SkinGpu) {
    const entries: GPUBindGroupLayoutEntry[] = [
      {
        binding: 0,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'uniform', hasDynamicOffset: true },
      },
      {
        binding: 1,
        visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT,
        buffer: { type: 'uniform' },
      },
    ]
    if (maps.length) entries.push(...this.textures!.materialLayoutEntries(maps))
    if (skin)
      entries.push({
        binding: skin.skinBinding,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      })
    return this.device.createBindGroupLayout({ entries })
  }

  private loadTextures() {
    return (this.loadingTextures ??= Promise.all([
      import('./textureGpu'),
      import('./materialTextures'),
    ]).then(([{ TextureUploads }, { materialTextures, materialLayoutEntries }]) => {
      if (this.disposed) return
      const pooled = (this.deviceCache.pooledTextures ??= new TextureUploads(this.device))
      this.textures = {
        uploads: new TextureUploads(this.device, pooled),
        materialTextures,
        materialLayoutEntries,
      }
    }))
  }

  private loadLiquidShade() {
    return (this.loadingLiquidShade ??= import('./liquidShade').then(
      ({ liquidShadeWGSL }) => {
        this.liquidShade = liquidShadeWGSL
      },
    ))
  }

  private shaderSource(code: string) {
    const modules = this.deviceCache.shaderModules
    let entry = modules.get(code)
    if (!entry) modules.set(code, (entry = { id: modules.size }))
    return entry
  }

  private shaderModule(code: string) {
    const entry = this.shaderSource(code)
    const cached = entry.module?.deref()
    if (cached) return cached
    const module = this.device.createShaderModule({
      code: globalThis.__peachStartWorldRenderer ? code : unrollLoops(code),
    })
    entry.module = new WeakRef(module)
    return module
  }

  private compilePipelineAsync(
    key: string,
    descriptor: () => GPURenderPipelineDescriptor,
    queued = true,
  ): Promise<GPURenderPipeline> {
    const ready = this.pipelines.get(key)
    if (ready) return Promise.resolve(ready)
    let pending = this.pendingPipelines.get(key)
    if (!pending) {
      // a scene can request hundreds at once. only keep a worker's worth of
      // metal descriptors and compiler intermediates in flight on each core.
      const compiling = this.deviceCache.compiling
      const previous =
        queued && compiling.length >= pipelinesInFlight() ? compiling.shift() : undefined
      const start = () => this.device.createRenderPipelineAsync(descriptor())
      pending = (previous ? previous.then(start, start) : start())
        .then((created) => {
          this.pipelines.set(key, created)
          this.pendingPipelines.delete(key)
          return created
        })
        .catch((error) => {
          this.pendingPipelines.delete(key)
          throw error
        })
      if (queued) compiling.push(pending)
      this.pendingPipelines.set(key, pending)
    }
    return pending
  }

  private createSkyPipeline(reflection: boolean, environment?: EnvironmentGpu) {
    const module = this.shaderModule(skyModuleCode(reflection, environment?.shader))
    return this.device.createRenderPipelineAsync({
      layout: environment
        ? this.pipelineLayout([
            this.sharedLayout,
            environment.emptyLayout,
            environment.layout,
          ])
        : this.deviceCache.clearLayout,
      vertex: { module, entryPoint: 'skyVertex' },
      fragment: {
        module,
        entryPoint: 'skyFragment',
        targets: [{ format: this.sceneFormat }],
      },
      depthStencil: {
        format: 'depth32float',
        depthWriteEnabled: false,
        depthCompare: 'always',
      },
      multisample: { count: reflection ? 1 : this.msaaCount },
    })
  }

  private loadReflectionSky() {
    const cachedReflectionSky = () => {
      let pending = this.deviceCache.reflectionSky.get(this.sceneFormat)
      if (!pending) {
        pending = this.createSkyPipeline(true).catch((error) => {
          this.deviceCache.reflectionSky.delete(this.sceneFormat)
          throw error
        })
        this.deviceCache.reflectionSky.set(this.sceneFormat, pending)
      }
      return pending
    }
    const { environment } = this
    // the pass that draws the reflection is in the lighting module
    return (this.loadingReflectionSky ??= Promise.all([
      environment
        ? (environment.reflectionSky ?? this.createSkyPipeline(true, environment.gpu))
        : cachedReflectionSky(),
      this.world.nativeWorld?.(6, 4),
    ])
      .then(([pipeline]) => {
        if (this.disposed) return
        if (environment) environment.reflectionSky = pipeline
        else this.reflectionSky = pipeline
      })
      .catch((error) => {
        this.loadingReflectionSky = undefined
        throw error
      }))
  }

  private loadEnvironment() {
    return (this.loadingEnvironment ??= Promise.all([
      import('./environmentGpu'),
      this.world.nativeWorld?.(6, 3),
    ]).then(async ([{ EnvironmentGpu }]) => {
      if (this.disposed) return
      const gpu = await EnvironmentGpu.create(
        this.device,
        this.shadowEntries(),
        this.laterComponents.includes(LightProbes),
        !this.unusedComponents.includes(Atmosphere),
        !this.unusedComponents.includes(ReflectionProbe),
        this.sceneFormat,
        !this.unusedComponents.includes(Skybox),
      )
      if (this.disposed) {
        gpu.neutral.destroy()
        return
      }
      for (const row of this.world.query(Skybox))
        gpu.textureIds.add(row.get(Skybox).texture)
      const [sky, reflectionSky] = await Promise.all([
        this.createSkyPipeline(false, gpu),
        this.reflectionsEnabled ? this.createSkyPipeline(true, gpu) : undefined,
        gpu.textureIds.size && this.loadTextures(),
        this.reflectionsEnabled && this.world.nativeWorld?.(6, 4),
      ])
      if (this.disposed) gpu.neutral.destroy()
      else this.environment = { gpu, sky, reflectionSky }
    }))
  }

  private loadLevels() {
    return (this.loadingLevels ??= Promise.all([
      import('./instanceLevels'),
      this.world.nativeWorld?.(6, 2),
    ]).then(([{ InstanceLevels }]) => {
      this.instanceLevels = new InstanceLevels(this.device)
    }))
  }

  private loadLightProbes() {
    return (this.loadingLightProbes ??= Promise.all([
      import('./lightProbesGpu'),
      this.loadEnvironment(),
      this.world.nativeWorld?.(6, 1),
      loadSceneLights(),
    ]).then(async ([{ LightProbesGpu, materialProbesWGSL }, , , lights]) => {
      const cache = this.deviceCache
      const probes = await (cache.lightProbes ??= LightProbesGpu.create(
        this.device,
        lights,
      ).catch((error) => {
        cache.lightProbes = undefined
        throw error
      }))
      if (this.disposed || !this.environment) return
      this.environment.gpu.shader += materialProbesWGSL
      this.lightProbes = probes
    }))
  }

  private loadAreaLights() {
    return (this.loadingAreaLights ??= Promise.all([
      import('./areaLightGpu'),
      this.world.nativeWorld?.(6, 4),
    ]).then(([{ areaLightWGSL }]) => {
      this.areaLight = areaLightWGSL
    }))
  }

  private currentSsrRoughnessCeiling() {
    let max = 0
    for (const row of this.world.query(ScreenSpaceReflections)) {
      const r = row.get(ScreenSpaceReflections).maxRoughness
      if (r > max) max = r
    }
    return Math.min(1, Math.max(0.05, max || 0.55))
  }

  private usesSsr(
    mat: Material,
    opaque: boolean,
    textures?: ReturnType<typeof materialTextures>,
  ) {
    if (!opaque || mat.shading !== 'lit' || mat.cameraMaterial || !this.ssr) return false
    const ceiling = this.ssrRoughnessCeiling
    return (
      materialMinRoughness(mat, textures) < ceiling ||
      (mat.clearcoat > 0 && mat.clearcoatRoughness < ceiling)
    )
  }

  private loadSsr() {
    return (this.loadingSsr ??= Promise.all([
      import('./ssrGpu'),
      this.world.nativeWorld?.(6, 4),
    ]).then(async ([{ ssrGpu, ssrWGSL }]) => {
      const gpu = await ssrGpu(this.device, 1, this.sceneFormat)
      if (this.disposed) gpu.dispose()
      else {
        this.ssrRoughnessCeiling = Math.max(
          this.ssrRoughnessCeiling,
          this.currentSsrRoughnessCeiling(),
        )
        this.ssr = { gpu, wgsl: ssrWGSL }
      }
    }))
  }

  private hasLocalLightShadow() {
    if (
      this.world.count(Shadow) === 0 ||
      (this.world.count(PointLight) === 0 && this.world.count(SpotLight) === 0)
    )
      return false
    for (const row of this.world.query(Shadow)) {
      if (this.world.has(row.id, PointLight) || this.world.has(row.id, SpotLight))
        return true
    }
    return false
  }

  private syncDirectionalShadowFeatures(): boolean {
    const cap = Math.min(4, this.quality.maxCascades)
    if (
      (this.dirShadowMask === 7 && this.dirShadowCascades >= cap) ||
      this.world.count(Shadow) === 0 ||
      this.world.count(DirectionalLight) === 0
    )
      return false
    let mask = this.dirShadowMask
    let cascades = this.dirShadowCascades
    for (const row of this.world.query(Shadow)) {
      if (!this.world.has(row.id, DirectionalLight)) continue
      const filter = row.get(Shadow).filter
      mask |= filter === 'pcss' ? 4 : filter === 'pcf' ? 2 : 1
      let count = 3
      if (this.world.has(row.id, ShadowBounds)) count = 3
      else if (this.world.has(row.id, Cascades))
        count = Math.max(1, Math.min(4, row.get(Cascades).count))
      const capped = Math.min(count, cap)
      if (capped > cascades) cascades = capped
    }
    if (mask === this.dirShadowMask && cascades === this.dirShadowCascades) return false
    this.dirShadowMask = mask
    this.dirShadowCascades = cascades
    return true
  }

  private get materialFeatures() {
    return (
      Number(Boolean(this.environment)) |
      (Number(Boolean(this.areaLight)) << 1) |
      (Number(Boolean(this.effects?.postPipelines.motion)) << 2) |
      (Number(this.reflectionsEnabled) << 3) |
      (Number(Boolean(this.lightProbes)) << 4) |
      (Number(Boolean(this.ssr)) << 5) |
      (Number(this.localShadows) << 6) |
      (Number(this.multiProbeVolumes) << 7) |
      (this.dirShadowMask << 8) |
      (this.dirShadowCascades << 11) |
      (this.ssrCeilingRevision << 14)
    )
  }

  private directionalShadows<T>(compile: (layer: number) => T) {
    // the native record has four slots. only layers below maxCascades can be drawn.
    const layers = Array<T>(4).fill(compile(0))
    for (let i = 1; i < Math.min(4, this.quality.maxCascades); i++) layers[i] = compile(i)
    return layers
  }

  private async prepareCorePipelines() {
    const cache = this.deviceCache
    let shadowMod: GPUShaderModule | undefined
    let clearMod: GPUShaderModule | undefined
    const shadowModule = () =>
      (shadowMod ??= this.shaderModule(moduleCode({}, { pass: 'shadow' })))
    const clearModule = () => (clearMod ??= this.shaderModule(clearModuleCode))
    const directional = this.directionalShadows((layer) =>
      this.compilePipelineAsync(`dir-shadow/${layer}`, () =>
        shadowDescriptor(shadowModule(), cache.dirShadowLayout, layer),
      ),
    )
    if (!cache.coreBase) {
      cache.coreBase = Promise.all([
        this.device.createRenderPipelineAsync(
          shadowDescriptor(shadowModule(), cache.atlasShadowLayout, 4),
        ),
        this.device.createRenderPipelineAsync({
          layout: 'auto',
          vertex: { module: clearModule(), entryPoint: 'depthClearVertex' },
          primitive: { topology: 'triangle-list' },
          depthStencil: {
            format: 'depth32float',
            depthWriteEnabled: true,
            depthCompare: 'always',
          },
        }),
        this.device.createComputePipelineAsync({
          label: 'clustered forward light assignment',
          layout: 'auto',
          compute: {
            module: this.shaderModule(clusterShader),
            entryPoint: 'assign',
          },
        }),
      ])
        .then(([atlasShadow, atlasClear, cluster]) => ({
          atlasShadow,
          atlasClear,
          cluster,
        }))
        .catch((error) => {
          cache.coreBase = undefined
          throw error
        })
    }
    const msaaKey = `${this.msaaCount}:${this.sceneFormat}`
    let msaaPromise = cache.coreMsaa.get(msaaKey)
    if (!msaaPromise) {
      const module = clearModule()
      const makeClear = (color: boolean) =>
        this.device.createRenderPipelineAsync({
          layout: cache.clearLayout,
          vertex: { module, entryPoint: 'depthClearVertex' },
          fragment: {
            module,
            entryPoint: 'cameraClear',
            targets: [
              { format: this.sceneFormat, writeMask: color ? GPUColorWrite.ALL : 0 },
            ],
          },
          depthStencil: {
            format: 'depth32float',
            depthWriteEnabled: true,
            depthCompare: 'always',
          },
          multisample: { count: this.msaaCount },
        })
      msaaPromise = Promise.all([makeClear(false), makeClear(true)])
        .then(([clearDepth, clearColor]): CoreMsaaPipelines => ({
          clear: [clearDepth, clearColor],
        }))
        .catch((error) => {
          cache.coreMsaa.delete(msaaKey)
          throw error
        })
      cache.coreMsaa.set(msaaKey, msaaPromise)
    }
    let skyPromise: Promise<GPURenderPipeline> | undefined
    if (!this.environment) {
      skyPromise = cache.coreSky.get(msaaKey)
      if (!skyPromise) {
        skyPromise = this.createSkyPipeline(false).catch((error) => {
          cache.coreSky.delete(msaaKey)
          throw error
        })
        cache.coreSky.set(msaaKey, skyPromise)
      }
    }
    const [base, msaa, shadows, defaultSky] = await Promise.all([
      cache.coreBase,
      msaaPromise,
      Promise.all(directional),
      skyPromise,
      this.reflectionsEnabled && this.loadReflectionSky(),
    ])
    this.shadowPipelines = shadows
    this.atlasShadowPipeline = base.atlasShadow
    this.atlasClearPipeline = base.atlasClear
    this.skyPipeline = this.environment?.sky ?? defaultSky!
    this.clearPipelines = msaa.clear
    this.clusterPipeline = base.cluster
  }

  private currentMaterial(asset: RenderMaterial) {
    return (
      !this.disposed &&
      this.nativeAssetIds.has(asset.id) &&
      recordOf(asset.sourceId)?.version === asset.version
    )
  }

  private ensureMaterialGpu(
    resolved: RenderMaterial,
    skin?: SkinGpu,
  ): MaterialGpu | undefined {
    const { id, value: mat } = resolved
    const prior = this.materialGpus.get(id)
    const existing = prior?.features === this.materialFeatures ? prior : undefined
    if (existing?.version === resolved.version && (!skin || existing.skin))
      return existing
    if (mat.liquid && !mat.ocean && !this.liquidShade) {
      this.load(this.loadLiquidShade(), id)
      return skin && !existing?.skin ? undefined : existing
    }
    if (needsTextures(mat) && !this.textures) {
      this.load(this.loadTextures(), id)
      return skin && !existing?.skin ? undefined : existing
    }
    const features = this.materialFeatures
    const pendingKey = `${id}:${resolved.version}:${features}:${Boolean(skin)}`
    if (this.pendingMaterials.has(pendingKey))
      return skin && !existing?.skin ? undefined : existing
    const textures = this.textures?.materialTextures(mat)
    const layout = this.materialBatchLayout(textures?.maps)
    const skinLayout = skin ? this.materialBatchLayout(textures?.maps, skin)! : undefined
    // perf: keep the descriptors from the cache lookup. rebuilding them on a
    // miss generated the same shader text twice at scene startup.
    const base = this.materialPipelines(mat, textures, layout)
    const skinned = skin && this.materialPipelines(mat, textures, skinLayout, skin)
    const install = (
      pipelines: MaterialPipelines<GPURenderPipeline>,
      skinReady?: MaterialPipelines<GPURenderPipeline>,
    ) => {
      const gpu = this.installMaterialGpu(
        resolved,
        pipelines,
        layout,
        textures,
        this.materialGpus.get(id)?.uniform,
      )
      if (skin && skinReady && skinLayout) {
        const [scene, reflection, motion, display, survey, ...shadows] = skinReady
        gpu.skin = {
          scene,
          reflection,
          motion,
          display,
          survey,
          shadows,
          layout: skinLayout,
        }
      }
      if ((base[4] && !pipelines[4]) || (skinned?.[4] && !skinReady?.[4]))
        this.surveyLater(id, gpu, base[4]?.compile, skinned?.[4]?.compile)
      return gpu
    }
    const ready = this.cachedPipelines(base)
    const skinReady = skinned && this.cachedPipelines(skinned)
    if (ready && (!skin || skinReady)) return install(ready, skinReady)
    const work = Promise.all([
      this.compileMaterial(base),
      skinned && this.compileMaterial(skinned),
    ])
      .then(([pipelines, skinPipelines]) => {
        if (this.currentMaterial(resolved) && this.materialFeatures === features)
          install(pipelines, skinPipelines)
      })
      .finally(() => {
        this.pendingMaterials.delete(pendingKey)
      })
    this.pendingMaterials.set(pendingKey, work)
    this.load(work, id)
    return skin && !existing?.skin ? undefined : existing
  }

  private oceanBindings() {
    this.oceanSurface ??= createOceanSurface(this.device, this.createLiquidBindings(true))
    return this.oceanSurface.gpu
  }

  private loadOcean() {
    return (this.loadingOcean ??= Promise.resolve()
      .then(async () => {
        if (this.disposed) return
        const surface = this.oceanBindings()
        const [{ OceanWaves }] = await Promise.all([
          import('./ocean'),
          this.world.nativeWorld?.(6, 1),
        ])
        if (this.disposed) return
        const ocean = await OceanWaves.create(this.device, surface)
        if (this.disposed) ocean.dispose()
        else this.ocean = ocean
      })
      .catch((error) => {
        this.loadingOcean = undefined
        throw error
      }))
  }

  private pipelineRequest(
    key: string,
    descriptor: () => GPURenderPipelineDescriptor,
  ): PipelineRequest {
    return {
      cached: this.pipelines.get(key),
      compile: () =>
        this.compilePipelineAsync(key, descriptor, !key.startsWith('survey/')),
    }
  }

  private cachedPipelines(
    requests: MaterialPipelines<PipelineRequest>,
  ): MaterialPipelines<GPURenderPipeline> | undefined {
    const [scene, reflection, motion, display, survey, ...shadows] = requests
    if (
      !scene.cached ||
      (reflection && !reflection.cached) ||
      (motion && !motion.cached) ||
      (display && !display.cached) ||
      (this.probesReady && survey && !survey.cached)
    )
      return
    const ready: MaterialPipelines<GPURenderPipeline> = [
      scene.cached,
      reflection?.cached,
      motion?.cached,
      display?.cached,
      survey?.cached,
    ]
    for (const shadow of shadows) {
      if (!shadow.cached) return
      ready.push(shadow.cached)
    }
    return ready
  }

  private async compileMaterial(
    requests: MaterialPipelines<PipelineRequest>,
  ): Promise<MaterialPipelines<GPURenderPipeline>> {
    const [scene, reflection, motion, display, survey, ...shadows] = requests
    return Promise.all([
      scene.compile(),
      reflection?.compile(),
      motion?.compile(),
      display?.compile(),
      this.probesReady ? survey?.compile() : undefined,
      ...shadows.map((shadow) => shadow.compile()),
    ])
  }

  private surveyLater(
    id: number,
    gpu: MaterialGpu,
    survey?: () => Promise<GPURenderPipeline>,
    skinSurvey?: () => Promise<GPURenderPipeline>,
  ) {
    if (!survey && !skinSurvey) return
    this.surveys.set(id, async () => {
      const [base, skinned] = await Promise.all([survey?.(), skinSurvey?.()])
      if (this.materialGpus.get(id) !== gpu) return
      gpu.survey = base
      if (gpu.skin) gpu.skin.survey = skinned
    })
    if (this.probesReady) this.compileSurveys()
  }

  private async prepareMaterials() {
    const assets = this.deviceCache.surfaces.collect(this.nativeAssetIds)
    await Promise.all([
      assets.some(({ asset }) => asset.value.ocean) && this.loadOcean(),
      ...assets.map(async ({ id, asset }) => {
        if (id !== asset.id) return
        if (needsTextures(asset.value)) await this.loadTextures()
        if (asset.value.liquid && !asset.value.ocean) await this.loadLiquidShade()
        const textures = this.textures?.materialTextures(asset.value)
        const layout = this.materialBatchLayout(textures?.maps)
        const requests = this.materialPipelines(asset.value, textures, layout)
        const pipelines = await this.compileMaterial(requests)
        if (this.currentMaterial(asset))
          this.surveyLater(
            id,
            this.installMaterialGpu(asset, pipelines, layout, textures),
            pipelines[4] ? undefined : requests[4]?.compile,
          )
      }),
    ])
  }

  private materialBatchLayout(maps: MaterialMap[] = [], skin?: SkinGpu) {
    if (!maps.length && !skin) return undefined
    const key = [
      skin ? 'skin' : '',
      ...maps.map((map) =>
        map.kind !== 'buffer' && map.slot ? `${map.kind}+` : map.kind,
      ),
    ].join('/')
    let layout = this.texturedLayouts.get(key)
    if (!layout)
      this.texturedLayouts.set(key, (layout = this.createBatchLayout(maps, skin)))
    return layout
  }

  private materialPipelines(
    mat: Material,
    textures: ReturnType<typeof materialTextures>,
    batchLayout: GPUBindGroupLayout | undefined,
    skin?: SkinGpu,
  ): MaterialPipelines<PipelineRequest> {
    const buffers = [
      ...vertexBuffersLayout,
      ...(skin ? [skin.skinVertexLayout] : []),
      ...(mat.instances?.levels ? [slotLayout] : []),
    ]
    const environment = this.environment?.gpu
    const own = mat.cameraMaterial
    const liquid = Boolean(mat.liquid || mat.decal || mat.reads) || mat.transmission > 0
    const opaque = (mat.alpha === 'opaque' || mat.alpha === 'mask') && !liquid
    const probes = opaque && !own && !mat.volume ? this.lightProbes : undefined
    const reflection = this.usesSsr(mat, opaque, textures) ? this.ssr : undefined
    const probeMirror = materialNeedsProbeMirror(mat, textures)
    const surfaces = textures ? undefined : this.deviceCache.surfaces.get(mat)?.group
    const dielectric = materialIsDielectric(mat, textures)
    const unitOcclusion = materialHasUnitOcclusion(mat, textures, surfaces)
    const matteSpread = materialMatteSpread(mat, textures)
    const fullRough = materialFullRough(mat, textures)
    // perf: a light capture program costs an iPhone about 1.5 s, so its surfaces share too.
    const surveySurfaces = isWebKitDevice(this.device) ? surfaces : undefined
    const earlySurveyBounds =
      !hasStandardMaps(mat) &&
      !(surveySurfaces ?? [mat.surface]).some((surface) =>
        surfaceHasDerivatives(surface, textures),
      )
    const source = (reflect: boolean, display = false, survey = false) =>
      survey
        ? moduleCode(mat, {
            pass: 'survey',
            maps: textures,
            skin,
            survey: probes?.survey(earlySurveyBounds),
            surfaces: surveySurfaces,
          })
        : moduleCode(mat, {
            reflectionBound: !reflect && liquid,
            reflect,
            multisampled: false,
            maps: textures,
            skin,
            liquidShade: this.liquidShade,
            environment: environment?.shader,
            areaLight: this.areaLight,
            ssr: !reflect && !display ? reflection?.wgsl : undefined,
            probeMirror,
            dielectric,
            unitOcclusion,
            matteSpread,
            fullRough,
            localShadows: this.localShadows,
            multiProbeVolumes: this.multiProbeVolumes,
            dirShadowMask: this.dirShadowMask,
            dirShadowCascades: this.dirShadowCascades,
            display,
            surfaces,
          })
    const primary = source(false)
    const makePipeline = (reflect: boolean, display = false, survey = false) => {
      const code =
        reflect || display || survey ? source(reflect, display, survey) : primary
      const decal = !reflect && Boolean(mat.decal)
      const ssr = !reflect && !display && !survey ? reflection : undefined
      const group3Layout = survey
        ? probes!.pipelines.capture
        : !reflect && liquid
          ? mat.ocean
            ? this.oceanBindings().layout
            : this.liquidBindings
          : ssr?.gpu.layout
      // perf: an attached texture costs webkit about 200 ms a program even when no code
      // reads it. unlit programs read no lights, so they leave the light group out. a light
      // probe's survey needs the group after it and gets an empty one: each builds in 0.45 s
      // instead of 1.2, and an iPhone's room light settles 12 s into a race, not 24 to 40.
      const lights = environment?.layout ?? this.shadowLayout
      const lightLayout = survey
        ? (environment?.emptyLayout ?? lights)
        : mat.shading === 'lit' || group3Layout
          ? lights
          : undefined
      const format = survey
        ? 'r8uint'
        : (own?.format ?? (display ? displayFormat : this.sceneFormat))
      const samples = reflect || own?.format || survey ? 1 : this.msaaCount
      const key = survey
        ? [
            'survey',
            mat.shading,
            layoutId(batchLayout ?? this.batchLayout),
            layoutId(lightLayout!),
            layoutId(group3Layout!),
            this.shaderSource(code).id,
          ].join('/')
        : [
            mat.alpha,
            mat.shading,
            reflect,
            display,
            format,
            mat.liquid,
            decal,
            Boolean(ssr),
            mat.depthWrite,
            mat.doubleSided,
            samples,
            layoutId(batchLayout ?? this.batchLayout),
            lightLayout ? layoutId(lightLayout) : 0,
            group3Layout ? layoutId(group3Layout) : 0,
            this.shaderSource(code).id,
          ].join('/')
      return this.pipelineRequest(key, () => {
        const layout =
          batchLayout || group3Layout || environment || !lightLayout
            ? this.pipelineLayout([
                this.sharedLayout,
                batchLayout ?? this.batchLayout,
                ...(lightLayout ? [lightLayout] : []),
                ...(group3Layout ? [group3Layout] : []),
              ])
            : this.materialLayout
        const module = this.shaderModule(own?.code?.(code) ?? code)
        return {
          layout,
          vertex: { module, entryPoint: 'vertexMain', buffers },
          fragment: {
            module,
            entryPoint: survey
              ? mat.shading === 'lit'
                ? 'captureLit'
                : 'captureUnlit'
              : mat.shading === 'lit'
                ? 'litMain'
                : 'unlitMain',
            targets: [
              {
                format,
                blend: own?.format || survey ? undefined : blendForAlpha(mat.alpha),
                ...(survey ? { writeMask: 0 } : undefined),
              },
            ],
          },
          primitive: {
            topology: 'triangle-list',
            cullMode: survey
              ? 'none'
              : decal
                ? 'front'
                : mat.doubleSided
                  ? 'none'
                  : 'back',
            frontFace: reflect ? 'cw' : 'ccw',
          },
          depthStencil: survey
            ? undefined
            : {
                format: 'depth32float',
                depthWriteEnabled: decal ? false : mat.depthWrite,
                depthCompare: decal ? 'greater-equal' : 'less',
              },
          multisample: { count: samples },
        }
      })
    }

    const motion = this.effects?.postPipelines.motion
    let velocity: PipelineRequest | undefined
    if (motion && opaque && mat.depthWrite && !own) {
      const code =
        moduleCode(mat, {
          pass: 'motion',
          maps: mat.vertex || mat.particles ? textures : undefined,
          skin,
        }) + motion.vertexWGSL
      const batchL = batchLayout ?? this.batchLayout
      const motionBuffers =
        !mat.vertex && !mat.particles && !skin
          ? positionBuffers(Boolean(mat.instances?.levels))
          : buffers
      velocity = this.pipelineRequest(
        `motion/${mat.doubleSided}/${this.msaaCount}/${layoutId(batchL)}/${this.shaderSource(code).id}`,
        () =>
          motion.material(
            this.shaderModule(code),
            this.pipelineLayout([
              this.sharedLayout,
              batchL,
              motion.empty,
              motion.vertices,
            ]),
            motionBuffers,
            mat.doubleSided,
            this.msaaCount,
          ),
      )
    }
    return [
      makePipeline(false),
      this.reflectionsEnabled && opaque && !own ? makePipeline(true) : undefined,
      velocity,
      mat.tonemapped || own ? undefined : makePipeline(false, true),
      probes ? makePipeline(false, false, true) : undefined,
      ...(!own &&
      (mat.alpha === 'mask' ||
        (mat.alpha === 'opaque' &&
          (mat.vertex || mat.instances || mat.particles || skin)))
        ? this.materialShadows(mat, textures, batchLayout, buffers, skin)
        : []),
    ]
  }

  private materialShadows(
    mat: Material,
    textures: ReturnType<typeof materialTextures>,
    batch: GPUBindGroupLayout | undefined,
    buffers: GPUVertexState['buffers'],
    skin?: SkinGpu,
  ) {
    const code = moduleCode(mat, {
      pass: 'shadow',
      maps: mat.alpha === 'mask' || mat.vertex || mat.particles ? textures : undefined,
      skin,
    })
    let module: GPUShaderModule | undefined
    const batchL = batch ?? this.batchLayout
    const directional = batch
      ? this.pipelineLayout([this.sharedLayout, batchL])
      : this.deviceCache.dirShadowLayout
    const atlas = batch
      ? this.pipelineLayout([this.sharedLayout, batchL, this.atlasTileReadLayout])
      : this.deviceCache.atlasShadowLayout
    const batchId = layoutId(batchL)
    const shadowBuffers =
      mat.alpha !== 'mask' && !mat.vertex && !mat.particles && !skin
        ? positionBuffers(Boolean(mat.instances?.levels))
        : buffers
    const makeShadow = (layer: number) =>
      this.pipelineRequest(
        `shadow/${mat.alpha}/${layer}/${batchId}/${this.shaderSource(code).id}`,
        () =>
          shadowDescriptor(
            (module ??= this.shaderModule(code)),
            layer === 4 ? atlas : directional,
            layer,
            mat.alpha === 'mask',
            shadowBuffers,
          ),
      )
    const sun = this.directionalShadows(makeShadow)
    // perf: only a lamp or spotlight that casts shadows draws the fifth. a game without one
    // built it for every caster, 8 programs and 4.5 s of an iPhone's compile lanes.
    return [...sun, this.localShadows ? makeShadow(4) : sun[0]!]
  }

  private installMaterialGpu(
    asset: RenderMaterial,
    [
      scenePipeline,
      reflectionPipeline,
      motion,
      displayPipeline,
      survey,
      ...shadowVariants
    ]: MaterialPipelines<GPURenderPipeline>,
    layout?: GPUBindGroupLayout,
    textures?: ReturnType<typeof materialTextures>,
    uniform = this.device.createBuffer({
      size: 112,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    }),
  ) {
    const mat = asset.value
    const liquid = Boolean(mat.liquid || mat.decal || mat.reads) || mat.transmission > 0
    const opaque = (mat.alpha === 'opaque' || mat.alpha === 'mask') && !liquid
    this.writeMaterialUniform(uniform, mat)
    const gpu: MaterialGpu = {
      version: asset.version,
      features: this.materialFeatures,
      uniform,
      scenePipeline,
      reflectionPipeline,
      motion,
      displayPipeline,
      survey,
      shadowVariants,
      layout,
      maps: textures?.maps,
      alpha: mat.alpha,
      liquid,
      ocean: Boolean(mat.ocean),
      ssr: this.usesSsr(mat, opaque, textures),
      sort: mat.sort,
    }
    this.materialGpus.set(asset.id, gpu)
    return gpu
  }

  private writeMaterialUniform(buffer: GPUBuffer, mat: Material) {
    const data = materialUniformScratch
    data[0] = mat.color[0]
    data[1] = mat.color[1]
    data[2] = mat.color[2]
    data[3] = mat.color[3]
    data[4] = mat.emissive[0]
    data[5] = mat.emissive[1]
    data[6] = mat.emissive[2]
    data[7] = mat.alphaCutoff
    data[8] = mat.roughness
    data[9] = mat.metalness
    data[10] = this.deviceCache.surfaces.get(mat)?.index ?? 0
    data[11] = mat.alpha === 'multiply' ? 1 : 0
    data[12] = mat.normalScale ?? 1
    data[13] = mat.gltf?.strength ?? 1
    data[14] = mat.clearcoatRoughness
    data[15] = mat.detailScale ?? 8
    data[16] = mat.transmission
    data[17] = mat.ior
    data[18] = mat.thickness
    data[19] = mat.clearcoat
    data[20] = mat.attenuationColor[0]
    data[21] = mat.attenuationColor[1]
    data[22] = mat.attenuationColor[2]
    data[23] = Number.isFinite(mat.attenuationDistance) ? mat.attenuationDistance : 0
    // dielectric reflectance at normal incidence from ior, scaled by specular (KHR_materials_ior, _specular)
    data[24] = ((mat.ior - 1) / (mat.ior + 1)) ** 2 * mat.specular
    data[25] = mat.environmentIntensity
    data[26] = mat.specular
    data[27] = mat.detailStrength ?? 0.35
    this.device.queue.writeBuffer(buffer, 0, data)
  }

  private ensureMeshGpu(id: number): MeshGpu | undefined {
    const rec = recordOf(id)
    if (!rec) return undefined
    const resolved = meshStore.resolve(id)
    if (!resolved) return undefined
    const g = resolved.value
    // perf: reuse static meshes until pool eviction, saving 6.8 MiB of uploads
    // on a view switch in the phone preview. only share across hosts that
    // accept packed indices. skin buffers depend on the world's animation hooks.
    const packedIndices = this.world.nativeWorld?.index16
    const meshes =
      resolved.record.pool && packedIndices && !g.skin
        ? this.deviceCache.pooledMeshes
        : this.meshBuffers
    const cached = meshes.get(resolved.id)
    const current = cached?.version === resolved.record.version ? cached : undefined
    const skinning = g.skin && sceneHooks.animated?.has(this.world)
    if (current && (!skinning || current.skin)) return current
    const data = !current && packedIndices ? packMesh(g) : g
    const packedAttrs = current
      ? undefined
      : packVertexAttributes(g, data.vertices.length / 9)
    if (skinning && !this.skinGpu) {
      this.loadingSkinGpu ??= import('./skinGpu').then((feature) => {
        if (!this.disposed) this.skinGpu = feature
      })
      this.load(this.loadingSkinGpu, standard)
    }
    const skin =
      skinning && g.skin
        ? this.skinGpu?.skinBuffer(this.device, g.skin, g.vertices.length / 9)
        : undefined
    if (current) {
      current.skin = skin
      markUploaded(resolved.id, resolved.record.gpu + (skin?.size ?? 0))
      return current
    }
    const vertices = this.device.createBuffer({
      size: Math.max(36, data.vertices.byteLength),
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    })
    this.device.queue.writeBuffer(vertices, 0, data.vertices)
    const indices = this.device.createBuffer({
      size: Math.max(4, data.indices.byteLength),
      usage: GPUBufferUsage.INDEX | GPUBufferUsage.COPY_DST,
    })
    this.device.queue.writeBuffer(indices, 0, data.indices)

    let attrs = this.defaultAttrsBuffer
    let attrsBytes = 0
    if (packedAttrs) {
      attrs = this.device.createBuffer({
        size: Math.max(attributeStride, packedAttrs.byteLength),
        usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
      })
      this.device.queue.writeBuffer(attrs, 0, packedAttrs)
      attrsBytes = attrs.size
    }

    const gpuBytes = vertices.size + indices.size + attrsBytes + (skin?.size ?? 0)
    const gpu: MeshGpu = {
      vertices,
      attrs,
      indices,
      index16: data.indices.BYTES_PER_ELEMENT === 2,
      count: g.indices.length,
      radius: g.radius,
      skin,
      version: resolved.record.version,
    }
    if (cached) destroyMesh(cached, this.defaultAttrsBuffer)
    meshes.set(resolved.id, gpu)
    markUploaded(resolved.id, gpuBytes)
    return gpu
  }

  private requestAsset(id: number) {
    if (this.nativeAssetIds.has(id)) return false
    const kind = recordOf(id)?.kind
    if (kind === 'effect') {
      if (this.effectIds.has(id)) return false
      this.effectIds.add(id)
      if (this.loadingPost && !this.loadingEffects) this.load(this.loadEffects(), id)
      else if (!this.textures && this.effects?.needsTextures([id]))
        this.load(this.loadTextures(), id)
      return true
    }
    if (kind === 'compute') {
      if (this.computeIds.has(id)) return false
      this.computeIds.add(id)
      if (this.loadingPost && !this.loadingComputes) this.load(this.loadComputes(), id)
      else if (this.loadingPost && !this.textures && this.computes?.needsTextures([id]))
        this.load(this.loadTextures(), id)
      return true
    }
    if (kind === 'buffer') {
      if (this.countBufferIds.has(id)) return false
      this.countBufferIds.add(id)
      if (this.loadingPost && !this.loadingComputes) this.load(this.loadComputes(), id)
      return true
    }
    if (kind !== 'mesh' && kind !== 'material' && kind !== 'renderTarget') return false
    this.nativeAssetIds.add(id)
    if (kind === 'renderTarget') {
      this.needsOutputs = true
      if (this.loadingPost && !this.loadingOutputs) {
        this.load(this.loadOutputs(), id)
      }
    }
    return true
  }

  private loadComputes() {
    return (this.loadingComputes ??= Promise.all([
      import('./computeGpu'),
      loadSceneLights(),
      this.world.nativeWorld?.(6, 2),
    ]).then(async ([{ ComputeGpu }, lights]) => {
      if (this.disposed) return
      const computes = new ComputeGpu(this.device, false, this.world, lights)
      this.computes = computes
      if (!this.textures && computes.needsTextures(this.computeIds))
        await this.loadTextures()
    }))
  }

  private loadOutputs() {
    return (this.loadingOutputs ??= Promise.all([
      import('./renderTargetGpu'),
      this.world.nativeWorld?.(6, 1),
      this.loadingPost,
    ]).then(([{ RenderTargetGpu }]) => {
      if (!this.disposed)
        this.outputs = new RenderTargetGpu(
          this.device,
          this.post,
          this.msaaCount,
          this.world,
        )
    }))
  }

  private loadCameraMaterials() {
    return (this.loadingCameraMaterials ??= Promise.all([
      import('./cameraMaterial'),
      this.world.nativeWorld?.(6, 1),
    ]).then(([{ CameraMaterials }]) => {
      this.cameraMaterials = new CameraMaterials()
    }))
  }

  private loadDepthOverlay(kind: keyof Renderer['depthOverlays']) {
    return (this.loadingDepthOverlays[kind] ??= Promise.all([
      this.world.nativeWorld?.(6, 4),
      kind === 'ao'
        ? import('./ambientOcclusionGpu').then(({ ambientOcclusionGpu }) =>
            ambientOcclusionGpu(this.device, 1, this.sceneFormat),
          )
        : import('./volumetricFogGpu').then(({ volumetricFogGpu }) =>
            volumetricFogGpu(
              this.device,
              1,
              moduleCode({}),
              this.sharedLayout,
              this.shadowLayout,
              this.sceneFormat,
            ),
          ),
    ]).then(([, overlay]) => {
      if (this.disposed) overlay.uniform.destroy()
      else this.depthOverlays[kind] = overlay
    }))
  }

  private loadEffects() {
    return (this.loadingEffects ??= Promise.all([
      import('./effectGpu'),
      loadSceneLights(),
      this.world.nativeWorld?.(6, 1),
      this.loadingPost,
    ]).then(async ([{ EffectGpu }, lights]) => {
      if (this.disposed) return
      const effects = await EffectGpu.create(
        this.device,
        this.post,
        this.outputFormat,
        false,
        lights,
      )
      if (this.disposed) return
      this.effects = effects
      await Promise.all([
        effects.prepare(this.effectIds),
        effects.needsTextures(this.effectIds) && this.loadTextures(),
      ])
    }))
  }

  private loadLens(kind: keyof Renderer['loadingLens']) {
    return (this.loadingLens[kind] ??= this.loadEffects().then(async () => {
      const effects = this.effects
      if (!effects || this.disposed) return
      if (kind === 'depthOfField') await effects.loadDepthOfField()
      else
        effects.postPipelines.motion = await import('./motionGpu').then(({ motionGpu }) =>
          motionGpu(this.device, effects, this.quality),
        )
    }))
  }

  private async loadTemporal() {
    const [{ temporalGpu }] = await Promise.all([
      import('./temporalGpu'),
      this.loadLens('motionBlur'),
    ])
    const effects = this.effects
    const motion = effects?.postPipelines.motion
    if (motion)
      effects.postPipelines.temporal = await temporalGpu(
        this.device,
        effects,
        motion.input,
        this.outputFormat,
      )
  }

  requestNativeAssets(ids?: Uint32Array) {
    if (!this.localShadows && this.hasLocalLightShadow()) {
      this.localShadows = true
      this.assetsChanged = true
    }
    if (!this.multiProbeVolumes && this.world.count(LightProbes) > 1) {
      this.multiProbeVolumes = true
      this.assetsChanged = true
    }
    if (this.syncDirectionalShadowFeatures()) {
      this.assetsChanged = true
    }
    if (this.ssr && this.world.count(ScreenSpaceReflections) > 0) {
      const ceiling = this.currentSsrRoughnessCeiling()
      if (ceiling > this.ssrRoughnessCeiling) {
        this.ssrRoughnessCeiling = ceiling
        this.ssrCeilingRevision++
        this.assetsChanged = true
      }
    }
    if (!ids?.length) return this.assetsChanged
    let changed = this.assetsChanged
    for (const id of ids) {
      if (id === 0 && this.oceanSurface) {
        if (!this.loadingOcean) this.load(this.loadOcean(), standard)
      } else if (id === 1 || id === 4) {
        const kind = id === 1 ? 'ao' : 'volumetricFog'
        this.load(this.loadDepthOverlay(kind), standard)
      } else if (id === 2) {
        this.load(this.loadEnvironment(), standard)
      } else if (id === 3) {
        this.load(this.loadAreaLights(), standard)
      } else if (id === 5 || id === 6) {
        const kind = id === 5 ? 'depthOfField' : 'motionBlur'
        this.load(this.loadLens(kind), standard)
      } else if (id === 7) {
        this.reflectionsEnabled = true
        this.load(this.loadReflectionSky(), standard)
      } else if (id === 8) {
        this.load(this.loadCameraMaterials(), standard)
      } else if (id === 9) {
        if (!this.lightProbes) this.load(this.loadLightProbes(), standard)
      } else if (id === 10 && !this.occlusion) {
        this.load(
          Promise.all([import('./occlusionGpu'), this.world.nativeWorld?.(6, 4)])
            .then(([{ occlusionGpu }]) => occlusionGpu(this.device, false))
            .then((occlusion) => {
              this.occlusion = occlusion
            }),
          standard,
        )
      } else if (id === 11 && !this.ssr) {
        this.load(this.loadSsr(), standard)
      } else if (recordOf(id)?.kind === 'texture') {
        const environment = this.environment?.gpu
        if (environment) {
          for (const row of this.world.query(Skybox))
            if (row.get(Skybox).texture === id) {
              if (!environment.textureIds.has(id)) {
                environment.textureIds.add(id)
                if (!this.textures) this.load(this.loadTextures(), id)
                changed = true
              }
              break
            }
          if (environment.textureIds.has(id)) continue
        }
        if (this.lutIds.has(id)) continue
        this.lutIds.add(id)
        if (!this.textures) this.load(this.loadTextures(), id)
        changed = true
      } else if (this.requestAsset(id)) changed = true
    }
    return changed
  }

  /** exports Dawn GPU asset handles for Peach native AOT compositor */
  nativeAssets() {
    this.assetsChanged = false
    const meshes: Array<{
      id: number
      vertices: GPUBuffer
      attrs: GPUBuffer
      indices: GPUBuffer
      index16: boolean
      count: number
      radius: number
      lods?: ReturnType<typeof meshLods>
      skin?: GPUBuffer
    }> = []
    for (const id of this.nativeAssetIds) {
      if (recordOf(id)?.kind !== 'mesh') continue
      const gpu = this.ensureMeshGpu(id)
      if (!gpu) continue
      meshes.push({
        id,
        vertices: gpu.vertices,
        attrs: gpu.attrs,
        indices: gpu.indices,
        index16: gpu.index16,
        count: gpu.count,
        radius: gpu.radius,
        lods: meshLods(id),
        skin: gpu.skin,
      })
    }
    const materials: Array<{
      id: number
      opaque: boolean
      liquid: boolean
      ocean: boolean
      ssr: boolean
      depthWrite: boolean
      shadows: boolean
      displaced: boolean
      defaultMaterial: boolean
      sort: number
      scene: GPURenderPipeline
      reflection?: GPURenderPipeline
      motion?: GPURenderPipeline
      display?: GPURenderPipeline
      survey?: GPURenderPipeline
      shadowVariants: GPURenderPipeline[]
      skin?: MaterialGpu['skin']
      uniform: GPUBuffer
      layout?: GPUBindGroupLayout
      maps?: ReturnType<TextureUploads['bind']>[]
      levels?: ReturnType<InstanceLevels['get']>
    }> = []
    // only the current cameras can keep this view's variants alive
    const variants = this.cameraMaterials?.variants
    if (variants) for (const id of variants.values()) this.nativeAssetIds.delete(id)
    const cameraMaterials = this.cameraMaterials?.assets(this.world, this.nativeAssetIds)
    releaseVariants(variants, this.nativeAssetIds)
    const uploads = this.textures?.uploads
    const skin = meshes.some((mesh) => mesh.skin) ? this.skinGpu : undefined
    const readers = new Set<number>()
    for (const { id, asset } of this.deviceCache.surfaces.collect(this.nativeAssetIds)) {
      const gpu = this.ensureMaterialGpu(asset, skin)
      if (!gpu) continue
      const mat = asset.value
      const opaque = (gpu.alpha === 'opaque' || gpu.alpha === 'mask') && !gpu.liquid
      const maps =
        uploads &&
        gpu.maps?.map((map) => uploads.bind(map, (target) => this.requestAsset(target)))
      if (maps?.includes(undefined)) continue
      let levels: ReturnType<InstanceLevels['get']>
      if (mat.instances?.levels && !mat.cameraMaterial) {
        levels = this.instanceLevels?.get(
          mat.instances.place,
          this.textures?.materialTextures(mat),
          (work) => this.load(work, id),
        )
        if (!levels) {
          if (!this.instanceLevels && !this.loadingLevels)
            this.load(this.loadLevels(), id)
          continue
        }
      }
      const record = {
        id,
        opaque,
        liquid: gpu.liquid,
        ocean: gpu.ocean,
        ssr: gpu.ssr,
        depthWrite: mat.depthWrite,
        shadows: opaque && !mat.cameraMaterial,
        displaced: Boolean(mat.vertex),
        defaultMaterial: id === standard,
        sort: gpu.sort,
        scene: gpu.scenePipeline,
        reflection: gpu.reflectionPipeline,
        motion: gpu.motion,
        display: gpu.displayPipeline,
        survey: gpu.survey,
        shadowVariants: gpu.shadowVariants,
        skin: skin && gpu.skin,
        uniform: gpu.uniform,
        layout: gpu.layout,
        maps,
        levels,
      }
      materials.push(record)
      // smoke that reads the scene still sorts among the other blended materials.
      if (mat.reads && !mat.liquid && !mat.decal && !mat.transmission) readers.add(id)
    }
    meshes.sort((a, b) => a.id - b.id)
    const order = (material: (typeof materials)[number]) =>
      material.opaque ? 0 : material.liquid && !readers.has(material.id) ? 1 : 2
    materials.sort((a, b) => order(a) - order(b) || a.sort - b.sort || a.id - b.id)
    const ocean = this.oceanSurface && {
      ...this.oceanSurface.gpu,
      ...this.ocean?.nativeResources(),
    }
    const luts = []
    if (uploads)
      for (const id of this.lutIds) {
        const { view, sampler } = uploads.get({ id, kind: '3d', srgb: false })
        if (recordOf(id)?.state === 'ready')
          luts.push({ id, group: this.post.lutGroup(view, sampler) })
      }
    const effects = this.effects?.assets(
      this.effectIds,
      uploads,
      (id) => this.requestAsset(id),
      (work, id) => this.load(work, id),
    )
    if (
      materials.some((material) => material.display) &&
      !this.displayLayer &&
      !this.loadingDisplayLayer
    ) {
      this.load(this.loadDisplayLayer(), standard)
    }
    return {
      meshes,
      materials,
      skinned: Boolean(skin),
      outputs: this.backing && this.outputs?.assets(this.nativeAssetIds, this.size),
      ocean,
      luts,
      ...this.depthOverlays,
      effects,
      computes: this.computes?.assets(
        this.computeIds,
        this.countBufferIds,
        uploads,
        (id) => this.outputs?.view(id),
        (work, id) => this.load(work, id),
      ),
      cameraMaterials: cameraMaterials?.length ? cameraMaterials : undefined,
      effectPost: this.effects?.postPipelines,
      displayLayer: this.displayLayer,
      occlusion: this.occlusion,
      ssr: this.ssr?.gpu,
      reflectionSky: this.reflectionSky,
      areaLights: Boolean(this.areaLight),
      environment: this.environment && {
        ...this.environment.gpu.assets(uploads),
        rayLighting: this.probesReady ? this.lightProbes?.pipelines : undefined,
        sky: this.environment.sky,
        reflectionSky: this.environment.reflectionSky,
        samples: this.msaaCount,
      },
    }
  }

  // lays the display layer, premultiplied, over the finished image
  private loadDisplayLayer() {
    return (this.loadingDisplayLayer ??= (() => {
      const cache = this.deviceCache
      // before 'taa' resolves the image, or straight onto the canvas
      const format =
        this.quality.antialias === 'taa' ? this.sceneFormat : this.outputFormat
      let pending = cache.displayLayers.get(format)
      if (!pending) {
        const module = this.shaderModule(/* wgsl */ `
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`)
        const over: GPUBlendComponent = {
          srcFactor: 'one',
          dstFactor: 'one-minus-src-alpha',
        }
        pending = this.device
          .createRenderPipelineAsync({
            layout: 'auto',
            vertex: { module, entryPoint: 'cover' },
            fragment: {
              module,
              entryPoint: 'over',
              targets: [{ format, blend: { color: over, alpha: over } }],
            },
          })
          .catch((error) => {
            cache.displayLayers.delete(format)
            throw error
          })
        cache.displayLayers.set(format, pending)
      }
      return Promise.all([pending, this.world.nativeWorld?.(6, 4)])
        .then(([pipeline]) => {
          if (!this.disposed) this.displayLayer = pipeline
        })
        .catch((error) => {
          this.loadingDisplayLayer = undefined
          throw error
        })
    })())
  }

  /** exports Dawn resources once at boot for Peach native AOT compositor */
  nativeResources() {
    return {
      device: this.device,
      frame: this.frameBuffer,
      batch: this.batchBuffer,
      sceneLayout: this.sharedLayout,
      batchLayout: this.batchLayout,
      shadowLayout: this.shadowLayout,
      atlasReadLayout: this.atlasTileReadLayout,
      shadowSampler: this.shadowSampler,
      liquidLayout: this.liquidBindings,
      reflectionSampler: this.reflectionSampler,
      atlasShadow: this.atlasShadowPipeline,
      atlasClear: this.atlasClearPipeline,
      sky: this.skyPipeline,
      clear: this.clearPipelines,
      shadows: this.shadowPipelines,
      clusterPipeline: this.clusterPipeline,
      clusterParams: this.clusterParamsBuffer,
      clusterCounts: this.clusterCountsBuffer,
      clusterIndices: this.clusterIndicesBuffer,
      postUniform: this.post.uniform,
      neutralLut: this.post.neutralLut,
      batchStride,
      maxBatches: this.maxBatches,
      frameStride,
      lightsPerCluster: this.quality.lightsPerCluster,
      maxCascades: this.quality.maxCascades,
      atlasSize: this.quality.shadowAtlas,
      sunShadow16: true,
      positionOnlyShadows: true,
      resolvedDepth: true,
      hdr11: this.sceneFormat === 'rg11b10ufloat',
      ...this.nativeAssets(),
    }
  }

  /** exports sized HDR/depth/reflection/post targets for Peach native AOT compositor */
  nativeTargets(width: number, height: number) {
    if (!this.backing || this.size[0] !== width || this.size[1] !== height) {
      this.backing = this.post.createTargets(width, height, this.msaaCount)
      this.size = [width, height]
      // a kernel's bindings name the targets it reads, and those follow this size
      if (this.computes && this.outputs) touchAsset(standard)
    }
    return {
      ...this.backing.native,
      outputs: this.outputs?.assets(this.nativeAssetIds, this.size),
    }
  }

  publishTargets(
    player: NativeScene,
    width: number,
    height: number,
    size: [number, number],
  ) {
    const previous = this.backing
    // a display layer reads in scene pixels. with taa it draws before the upscale.
    const direct = this.quality.antialias !== 'taa'
    if (direct && this.displayLayer) {
      width = size[0]
      height = size[1]
    }
    this.stretched = direct && (width !== size[0] || height !== size[1])
    // the compositor can still be encoding with the old textures until this call returns.
    player(0, width, height, this.nativeTargets(...size))
    if (previous !== this.backing) previous?.dispose()
    if (!this.computes) this.outputs?.releaseRetired()
  }

  publishAssets(player: NativeScene) {
    if (this.stretched && this.displayLayer)
      this.publishTargets(player, ...this.size, this.size)
    player(6, this.nativeAssets())
    // compute bindings can hold the old output views until the asset swap.
    this.outputs?.releaseRetired()
  }

  dispose() {
    this.disposed = true
    this.deviceCache.renderers.delete(this)
    this.unsubEvict()
    this.unsubAsset()
    releaseVariants(this.cameraMaterials?.variants)
    this.textures?.uploads.dispose()
    for (const b of [
      this.frameBuffer,
      this.batchBuffer,
      this.clusterParamsBuffer,
      this.clusterCountsBuffer,
      this.clusterIndicesBuffer,
    ])
      b?.destroy()
    for (const mesh of this.meshBuffers.values())
      destroyMesh(mesh, this.defaultAttrsBuffer)
    for (const mat of this.materialGpus.values()) mat.uniform.destroy()
    this.post?.dispose()
    for (const overlay of Object.values(this.depthOverlays)) overlay.uniform.destroy()
    this.ocean?.dispose()
    this.oceanSurface?.dispose()
    this.ssr?.gpu.dispose()
    this.environment?.gpu.neutral.destroy()
    this.backing?.dispose()
    this.outputs?.dispose()
  }
}
