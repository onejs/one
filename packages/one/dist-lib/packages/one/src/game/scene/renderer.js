import T from"typegpu";import*as m from"typegpu/data";import{gpuDevice as ne}from"../../platform/gpuDevice.js";import{markUploaded as _,onAssetEvict as oe,recordOf as S,touchAsset as le}from"../assets.js";import{AmbientOcclusion as ce,AreaLight as ue,ColorGrade as X,DepthOfField as de,meshStore as fe,MotionBlur as pe,PlanarReflection as he,renderMaterial as L,standard as x,VolumetricFog as me}from"./components.js";import{Atmosphere as ve,ReflectionProbe as ye,Skybox as z}from"./environment.js";import{fogWGSL as ge}from"./fog.js";import{sceneHooks as Pe}from"./input.js";import{CLUSTER_COUNT as H,CLUSTER_X as O,CLUSTER_Y as D,CLUSTER_Z as we,clusterShader as xe}from"./lighting.js";import{createOceanSurface as be,spectralSurface as Ge}from"./oceanSurface.js";import{hdrFormat as V,PostStack as Se}from"./post.js";import{resolveQuality as Le}from"./quality.js";import{attributeStride as j,LightInput as Ue,packVertexAttributes as ke,Surface as W,SurfaceInput as re,VertexInput as Be,VertexOutput as Re}from"./surface.js";import{billboardBit as Ce,entityIndexMask as Me}from"./visibility.js";var ze="rgba8unorm",K=256,Y=1024,Te=64,Q=268435456,Ae=536870912,qe=4,Ee=196,Ie=(n,e,t,i,r=!1)=>`
struct DirLight {
  dirIlluminance: vec4f,
  colorAngular: vec4f,
}

struct GpuLight {
  posRange: vec4f,
  colorIntensity: vec4f,
  dirInner: vec4f,
  outerKindShadowLayers: vec4u,
}

struct GpuAtlasTile {
  viewProj: mat4x4f,
  rectBias: vec4f,     // x, y, size (in 0..1 atlas UV), depthBias
  filterParams: vec4f, // normalBias, softness, filterKind, unused
}

struct Frame {
  viewProj: mat4x4f,
  view: mat4x4f,
  camera: vec4f,
  skyZenith: vec4f,
  skyHorizon: vec4f,
  skyGround: vec4f,
  ambient: vec4f,
  fogColorNear: vec4f,
  fogParams: vec4f,
  renderParams: vec4f,
  clusterParams: vec4f,
  viewportParams: vec4f,
  sunShadowParams: vec4f,
  sunShadowMeta: vec4f,
  cascadeSplits: vec4f,
  cascadeMats: array<mat4x4f, 4>,
  dirLights: array<DirLight, ${qe}>,
  atlasParams: vec4f,
  displayParams: vec4f,
  clearColor: vec4f,
  viewportOrigin: vec2f,
  casterMask: u32,
  reflectionEnabled: f32,
}

struct MaterialUniform {
  color: vec4f,
  emissive: vec4f,     // rgb, alphaCutoff
  pbr: vec4f,          // roughness, metalness, alphaMask, multiply
  mapParams: vec4f,    // normal scale, glTF occlusion strength, clearcoat roughness
  layers: vec4f,       // transmission, ior, thickness, clearcoat
  attenuation: vec4f,  // rgb, distance (0 when unattenuated)
  response: vec4f,     // dielectric f0, environmentIntensity, specular
}

struct Batch { offset: u32, tileIndex: u32 }

@group(0) @binding(0) var<uniform> frame: Frame;
@fragment fn cameraClear() -> @location(0) vec4f { return frame.clearColor; }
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

${t??""}
${i??""}

struct VertexIn {
  @location(0) position: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,
  ${e?.skinInputs??""}
  ${n?"@location(9) particlePose: vec4f, @location(10) particleColor: vec4f,":""}
}

struct VertexOut {
  @builtin(position) clip: vec4f,
  @location(0) world: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec4f,
  @location(3) emissive: f32,
  @location(4) local: vec3f,
  @location(5) @interpolate(flat) localEye: vec3f,
  @location(6) oceanDomain: vec2f,
  @location(7) @interpolate(flat) seaLevel: f32,
  @location(8) uv: vec2f,
  @location(9) custom: vec4f,
  @location(10) @interpolate(flat) instanceCustom: vec4f,
  @location(11) @interpolate(flat) entityFlags: u32,
  @location(12) uv1: vec2f,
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
  let e = entry & ${Me}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${Ce}u) != 0u) {
    let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
    let up = normalize(vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y));
    let facing = mat3x3f(right, up, cross(right, up));
    out.world = facing * (position * s) + p;
    out.normal = normalize(facing * (normal / max(abs(s), vec3f(1e-5))));
    if (vertexHook) {
      out.local = position;
      out.transform = mat4x4f(vec4f(facing[0] * s.x, 0.0), vec4f(facing[1] * s.y, 0.0), vec4f(facing[2] * s.z, 0.0), vec4f(p, 1.0));
    }
    if (volumeOutput) { out.localEye = (transpose(facing) * (eyePosition() - p)) / s; }
    return out;
  }
  let q = vec4At(capacity * 3u, e);
  out.world = rotate(q, position * s) + p;
  out.normal = normalize(rotate(q, normal / max(abs(s), vec3f(1e-5))));
  if (vertexHook) {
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

${e?.skinShader??""}

${r?"fn geometryVertex(in: VertexIn, instance: u32)":"@vertex fn vertexMain(in: VertexIn, @builtin(instance_index) instance: u32)"} -> VertexOut {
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
  ${n?"if (in.particlePose.w <= 0.0) { out.clip = vec4f(2.0, 2.0, 2.0, 1.0); }":""}
  out.world = world;
  out.normal = vertex.normal;
  let entTint = select(vec4f(tint[e * 4u], tint[e * 4u + 1u], tint[e * 4u + 2u], tint[e * 4u + 3u]), vec4f(1.0), generatedBatch);
  out.color = vec4f(in.color, 1.0 - in.oneMinusAlpha) * entTint * matUniform.color ${n?"* in.particleColor":""};
  out.emissive = select(tint[capacity * 4u + e], 0.0, generatedBatch);
  out.local = in.position;
  out.localEye = placed.localEye;
  out.oceanDomain = placed.world.xz;
  out.seaLevel = placed.world.y;
  out.uv = in.uv;
  out.uv1 = in.uv1;
  out.custom = vertex.custom;
  out.instanceCustom = custom;
  out.entityFlags = placed.flags;
  return out;
}

fn instanceCustom(entity: u32) -> vec4f {
  if (generatedBatch) { return vec4f(0.0); }
  let c = u32(frame.renderParams.y) * 5u + entity * 4u;
  return vec4f(tint[c], tint[c + 1u], tint[c + 2u], tint[c + 3u]);
}

override shadowLayer: u32 = 0u;

struct ShadowVertex {
  @builtin(position) clip: vec4f,
  @location(0) uv: vec2f,
  @location(1) uv1: vec2f,
  @location(2) alpha: f32,
}

fn shadowVertex(in: VertexIn, entity: u32, clip: vec4f) -> ShadowVertex {
  return ShadowVertex(${n?"select(clip, vec4f(2.0, 2.0, 2.0, 1.0), in.particlePose.w <= 0.0)":"clip"},
    in.uv, in.uv1, (1.0 - in.oneMinusAlpha) * select(tint[entity * 4u + 3u], 1.0, generatedBatch) * matUniform.color.a ${n?"* in.particleColor.a":""});
}

@vertex fn shadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let clip = frame.cascadeMats[shadowLayer] * vec4f(shadowPosition(in, placed), 1.0);
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${Q}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${Q}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), skip));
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

fn geometrySchlickGGX(ndv: f32, roughness: f32) -> f32 {
  let r = roughness + 1.0;
  let k = (r * r) / 8.0;
  return ndv / (ndv * (1.0 - k) + k);
}

fn geometrySmith(ndv: f32, ndl: f32, roughness: f32) -> f32 {
  return geometrySchlickGGX(ndv, roughness) * geometrySchlickGGX(ndl, roughness);
}

fn fresnelSchlick(cosTheta: f32, f0: vec3f) -> vec3f {
  return f0 + (1.0 - f0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

fn envSky(d: vec3f) -> vec3f {
  return select(mix(frame.skyHorizon.rgb, frame.skyGround.rgb, sqrt(min(-d.y, 1.0))), mix(frame.skyHorizon.rgb, frame.skyZenith.rgb, smoothstep(0.0, 0.68, d.y)), d.y >= 0.0);
}

fn filteredSky(d: vec3f, spread: f32) -> vec3f {
  ${t?`
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    return environmentSky(d, envSky(d), spread);
  }
  `:""}
  let t = normalize(cross(d, select(vec3f(0.0, 1.0, 0.0), vec3f(1.0, 0.0, 0.0), abs(d.y) > 0.9)));
  let b = cross(d, t);
  var sum = envSky(d);
  var weight = 1.0;
  for (var ring = 1.0; ring < 3.0; ring += 1.0) {
    let a = spread * ring * 0.5;
    for (var k = 0.0; k < 6.0; k += 1.0) {
      let phi = k * 1.0472 + ring * 0.5236;
      sum += envSky(d * cos(a) + (t * cos(phi) + b * sin(phi)) * sin(a)) * cos(a);
      weight += cos(a);
    }
  }
  return sum / weight;
}

fn envLight(d: vec3f, spread: f32, world: vec3f) -> vec3f {
  ${t?`
  let probe = probeLight(world, d, spread);
  if (probe.a >= 1.0) { return probe.rgb * frame.displayParams.x; }
  return mix(filteredSky(d, spread), probe.rgb, probe.a) * frame.displayParams.x;
  `:"return filteredSky(d, spread) * frame.displayParams.x;"}
}

var<private> transmissionBase: vec3f;
var<private> transmissionRoughness: f32;

// the clear coat's specular lobe, already weighted by its own fresnel at the end
fn coatSpecular(n: vec3f, v: vec3f, l: vec3f, roughness: f32, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let ndv = max(dot(n, v), 0.001);
  let ndh = max(dot(n, normalize(v + l)), 0.0);
  let spec = distributionGGX(ndh, roughness) * geometrySmith(ndv, ndl, roughness) / max(4.0 * ndv * ndl, 0.001);
  return vec3f(spec) * radiance * ndl / 0.04;
}

fn evalBrdf(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, roughness: f32, metalness: f32, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let ndv = max(dot(n, v), 0.001);
  let h = normalize(v + l);
  let ndh = max(dot(n, h), 0.0);
  let hdv = max(dot(h, v), 0.0);
  let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
  let f90 = mix(matUniform.response.z, 1.0, metalness);
  let f = f0 + (f90 - f0) * pow(clamp(1.0 - hdv, 0.0, 1.0), 5.0);
  let d = distributionGGX(ndh, roughness);
  let g = geometrySmith(ndv, ndl, roughness);
  let spec = (d * g * f) / max(4.0 * ndv * ndl, 0.001);
  let kd = (vec3f(1.0) - f) * (1.0 - metalness);
  let diff = kd * albedo / PI;
  return (diff + spec) * radiance * ndl;
}

fn sampleDirectionalShadow(world: vec3f, normal: vec3f) -> f32 {
  let count = u32(frame.sunShadowParams.x);
  if (count == 0u) { return 1.0; }
  let shadowSize = max(frame.sunShadowMeta.x, 256.0);
  let texel = 1.0 / shadowSize;
  let bias = frame.sunShadowParams.y * texel * 1.5;
  let normalOffset = frame.sunShadowParams.z * texel * 20.0;
  let softness = frame.sunShadowParams.w * texel * 1.5;
  let filterKind = u32(frame.sunShadowMeta.y);
  for (var layer = 0u; layer < count; layer++) {
    let p = frame.cascadeMats[layer] * vec4f(world + normal * normalOffset, 1.0);
    let ndc = p.xyz / p.w;
    let uv = vec2f(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
    let margin = select(texel * 2.0, 0.0, layer + 1u == count);
    if (any(uv < vec2f(margin)) || any(uv > vec2f(1.0 - margin)) || ndc.z < 0.0 || ndc.z > 1.0) { continue; }
    let z = ndc.z - bias;
    if (filterKind == 0u || softness <= 0.0) {
      return textureSampleCompareLevel(shadowMap, shadowSampler, uv, i32(layer), z);
    }
    var sum = 0.0;
    for (var x = -1; x <= 1; x++) {
      for (var y = -1; y <= 1; y++) {
        sum += textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(f32(x), f32(y)) * softness, i32(layer), z);
      }
    }
    return sum / 9.0;
  }
  return 1.0;
}

fn sampleAtlasShadow(tileIdx: u32, world: vec3f, normal: vec3f) -> f32 {
  let tile = atlasTiles[tileIdx];
  let p = tile.viewProj * vec4f(world + normal * tile.filterParams.x * 16.0, 1.0);
  if (p.w <= 0.0) { return 1.0; }
  let ndc = p.xyz / p.w;
  let localUv = vec2f(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
  if (any(localUv < vec2f(0.002)) || any(localUv > vec2f(0.998)) || ndc.z < 0.0 || ndc.z > 1.0) { return 1.0; }
  let atlasUv = tile.rectBias.xy + localUv * tile.rectBias.z;
  let z = ndc.z - tile.rectBias.w * 2.0;
  let filterKind = u32(tile.filterParams.z);
  let soft = tile.filterParams.y * tile.rectBias.z;
  if (filterKind == 0u || soft <= 0.0) {
    return textureSampleCompareLevel(shadowAtlas, shadowSampler, atlasUv, z);
  }
  let s = soft;
  var sum = 0.0;
  sum += textureSampleCompareLevel(shadowAtlas, shadowSampler, atlasUv + vec2f(-s, -s), z);
  sum += textureSampleCompareLevel(shadowAtlas, shadowSampler, atlasUv + vec2f(s, -s), z);
  sum += textureSampleCompareLevel(shadowAtlas, shadowSampler, atlasUv + vec2f(-s, s), z);
  sum += textureSampleCompareLevel(shadowAtlas, shadowSampler, atlasUv + vec2f(s, s), z);
  return sum * 0.25;
}

fn cubeFaceIndex(d: vec3f) -> u32 {
  let a = abs(d);
  if (a.x >= a.y && a.x >= a.z) { return select(1u, 0u, d.x >= 0.0); }
  if (a.y >= a.x && a.y >= a.z) { return select(3u, 2u, d.y >= 0.0); }
  return select(5u, 4u, d.z >= 0.0);
}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vp = frame.view * vec4f(world, 1.0);
  let depth = max(-vp.z, frame.clusterParams.x);
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let zNorm = clamp(log(depth / near) / log(far / near), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${we}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${O})), ${O-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${D})), ${D-1}u);
  return cx + cy * ${O}u + cz * ${O*D}u;
}

${ge}
fn mist(world: vec3f) -> f32 {
  let eye = eyePosition();
  return fogAmount(world - eye, eye, frame.fogColorNear.w, frame.fogParams, frame.camera.w);
}

fn finish(rgb: vec3f, world: vec3f) -> vec3f {
  let fogRadiance = frame.fogColorNear.rgb * frame.displayParams.x;
  return mix(rgb, fogRadiance, mist(world));
}

@fragment fn litMain(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  var n = normalize(in.normal);
  if (!front) { n = -n; }
  let view = normalize(eyePosition() - in.world);
  let screen = (in.clip.xy - frame.viewportOrigin.xy) / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, n, view, screen);
  let sn = normalize(surf.normal);
  let du = dpdx(sn);
  let dv = dpdy(sn);
  let normalKernel = min(0.3 * (dot(du, du) + dot(dv, dv)), 0.2);
  if (matUniform.pbr.z > 0.5 && surf.color.a < matUniform.emissive.w) { discard; }
  if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
  if (matUniform.pbr.w > 0.5) { return vec4f(surf.color.rgb * surf.color.a, surf.color.a); }

  transmissionBase = surf.color.rgb;
  transmissionRoughness = surf.roughness;
  let albedo = surf.color.rgb * (1.0 - matUniform.layers.x);
  let roughness = filteredRoughness(clamp(surf.roughness, 0.04, 1.0), normalKernel);
  let coat = matUniform.layers.w;
  let coatRoughness = filteredRoughness(clamp(matUniform.mapParams.z, 0.04, 1.0), normalKernel);
  var coated = vec3f(0.0);
  let metalness = clamp(surf.metalness, 0.0, 1.0);
  let receivesShadow = (in.entityFlags & ${Ae}u) == 0u;

  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * (1.0 - metalness * 0.85) * hemiColor * (frame.ambient.w / PI) * surf.occlusion;

  if (frame.displayParams.y + frame.displayParams.z > 0.0) {
    let r = roughness * vec4f(-1.0, -0.0275, -0.572, 0.022) + vec4f(1.0, 0.0425, 1.04, -0.04);
    let a = min(r.x * r.x, exp2(-9.28 * max(dot(sn, view), 0.0))) * r.x + r.y;
    let ab = vec2f(-1.04, 1.04) * a + r.zw;
    let spec = mix(vec3f(matUniform.response.x), albedo, metalness) * ab.x + ab.y * mix(matUniform.response.z, 1.0, metalness);
    let environment = surf.occlusion * matUniform.response.y;
    radiance += (albedo * (1.0 - metalness) * (1.0 - spec) * envLight(sn, 1.3, in.world) * frame.displayParams.y + spec * envLight(reflect(-view, sn), min(1.3, roughness * roughness * 1.6), in.world) * frame.displayParams.z) * environment;
    if (coat > 0.0) {
      coated += envLight(reflect(-view, n), min(1.3, coatRoughness * coatRoughness * 1.6), in.world) * frame.displayParams.z * environment;
    }
  }

  let dirCount = u32(frame.renderParams.z);
  for (var i = 0u; i < dirCount; i++) {
    let dl = frame.dirLights[i];
    let l = dl.dirIlluminance.xyz;
    let shadow = select(1.0, sampleDirectionalShadow(in.world, sn), i == 0u && receivesShadow);
    let color = dl.colorAngular.rgb * dl.dirIlluminance.w;
    let lux = color * shadow;
    radiance += shadeLight(albedo, sn, view, l, color, shadow, roughness, metalness, in.world);
    if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, lux); }
  }

  let localCount = u32(frame.renderParams.w);
  if (localCount > 0u) {
    let cid = clusterIndexFor(in.clip, in.world);
    let count = clusterCounts[cid];
    let base = cid * u32(frame.clusterParams.z);
    for (var k = 0u; k < count; k++) {
      let li = clusterIndices[base + k];
      let light = lights[li];
      ${i?`if (light.outerKindShadowLayers.y >= 2u) {
        radiance += rectangleLight(light, in.world, albedo, sn, view, roughness, metalness);
        continue;
      }`:""}
      let toL = light.posRange.xyz - in.world;
      let distSq = dot(toL, toL);
      let range = light.posRange.w;
      if (distSq >= range * range) { continue; }
      let dist = sqrt(max(distSq, 1e-4));
      let l = toL / dist;
      let win = clamp(1.0 - pow(dist / range, 4.0), 0.0, 1.0);
      let atten = (win * win) / (distSq + 0.01);
      var spot = 1.0;
      let kind = light.outerKindShadowLayers.y;
      if (kind == 1u) {
        let cosAngle = dot(-l, light.dirInner.xyz);
        let outerCos = bitcast<f32>(light.outerKindShadowLayers.x);
        spot = smoothstep(outerCos, light.dirInner.w, cosAngle);
        if (spot <= 0.0) { continue; }
      }
      var shadow = 1.0;
      let shadowSlot = light.outerKindShadowLayers.z;
      if (shadowSlot > 0u && receivesShadow) {
        let tileIdx = select(shadowSlot - 1u + cubeFaceIndex(-l), shadowSlot - 1u, kind == 1u);
        shadow = sampleAtlasShadow(tileIdx, in.world, sn);
      }
      let color = light.colorIntensity.rgb * (light.colorIntensity.w / (4.0 * PI)) * atten * spot;
      let lux = color * shadow;
      radiance += shadeLight(albedo, sn, view, l, color, shadow, roughness, metalness, in.world);
      if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, lux); }
    }
  }

  if (coat > 0.0) {
    let fc = coat * fresnelSchlick(max(dot(n, view), 0.0), vec3f(0.04)).x;
    radiance = radiance * (1.0 - fc) + coated * fc;
  }
  radiance += surf.emissive * frame.displayParams.x + albedo * in.emissive * frame.displayParams.x;
  return blendColor(shade(radiance, surf.color.a, in, sn, view));
}

@fragment fn unlitMain(in: VertexOut) -> @location(0) vec4f {
  if (volumeOutput) {
    let ray = normalize(in.local - in.localEye);
    let integrated = volumeScatter(in.color, in.local, ray, frame.camera.w);
    if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
    let scale = frame.displayParams.x;
    return blendColor(vec4f(integrated.rgb * scale, integrated.a * (1.0 - mist(in.world) * 0.72)));
  }
  let n = normalize(in.normal);
  let view = normalize(eyePosition() - in.world);
  let screen = (in.clip.xy - frame.viewportOrigin.xy) / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, n, view, screen);
  if (matUniform.pbr.z > 0.5 && surf.color.a < matUniform.emissive.w) { discard; }
  if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
  if (matUniform.pbr.w > 0.5) { return vec4f(surf.color.rgb * surf.color.a, surf.color.a); }
  let scale = frame.displayParams.x;
  return blendColor(shade((surf.color.rgb * (1.0 + in.emissive) + surf.emissive) * scale, surf.color.a, in, surf.normal, view));
}

@vertex fn depthClearVertex(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  return vec4f(p, 1.0, 1.0);
}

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
  return ${t?"environmentSky(ray, col, 0.0)":"col"} * skyScale;
}

@fragment fn skyFragment(in: SkyOut) -> @location(0) vec4f {
  let ray = normalize(in.ray) * vec3f(1.0, select(1.0, -1.0, reflectionPass), 1.0);
  var rgb = skyRadiance(ray, true);
  if (frame.fogParams.y > 0.0 || frame.fogParams.x > frame.fogColorNear.w) {
    let air = mist(eyePosition() + ray * max(45.0, frame.fogParams.x));
    let fogRadiance = frame.fogColorNear.rgb * frame.displayParams.x;
    rgb = mix(rgb, fogRadiance, air * (1.0 - smoothstep(-0.02, 0.28, ray.y)));
  }
  let opacity = select(1.0, 0.0, reflectionPass);
  return vec4f(rgb, opacity);
}
`,Oe=`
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
`,Fe=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,De=n=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${n?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,Ve=`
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
`,$e=`
fn seaFresnel(cosine: f32) -> f32 {
  let grazing = 1.0 - clamp(cosine, 0.0, 1.0);
  let square = grazing * grazing;
  return 0.0204 + 0.9796 * (square * square * grazing);
}

fn sunGlints(world: vec3f, n: vec3f, v: vec3f, variance: f32) -> vec3f {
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
  return sun.colorAngular.rgb * (sun.dirIlluminance.w / PI) * energy * sampleDirectionalShadow(world, n);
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
  let mirror = mirroredAt(in.world, sea.normal, 0.105);
  let environment = mix(sky, mirror.color, mirror.coverage);
  let grazing = seaFresnel(dot(view, sea.normal));
  var backlit = 0.0;
  if (u32(frame.renderParams.z) > 0u) {
    backlit = pow(max(0.0, dot(-view, frame.dirLights[0].dirIlluminance.xyz)), 4.0)
      * smoothstep(0.12, 0.65, in.world.y - in.seaLevel) * (1.0 - grazing);
  }
  let radiance = mix(transmitted, environment, grazing) + sunGlints(in.world, sea.normal, view, sea.variance)
    + backlit * vec3f(0.017, 0.105, 0.081) * scale;
  let air = mist(in.world) * smoothstep(25.0, 112.0, sight);
  var lit = mix(radiance, frame.fogColorNear.rgb * scale, air);
  if (sight > 82.0) {
    lit = mix(lit, skyInAir(-view), smoothstep(82.0, 165.0, sight));
  }
  let caps = vec3f(0.48, 0.54, 0.52) * (0.75 + 0.28 * max(0.0, sea.normal.y)) * scale;
  let whitecaps = mix(lit, caps, clamp(sea.foam, 0.0, 1.0) * 0.67 * (1.0 - smoothstep(49.0, 135.0, sight)));
  let surface = liquidSurface(vec4f(whitecaps / scale, 1.0), in.world, sea.normal, view, frame.camera.w, depth);
  return vec4f(surface.rgb * scale, surface.a);
}
`,$={volume:T.fn([m.vec4f,m.vec3f,m.vec3f,m.f32],m.vec4f)`(c, p, r, t) { return c; }`,liquid:T.fn([m.vec4f,m.vec3f,m.vec3f,m.vec3f,m.f32,m.f32],m.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:T.fn([m.vec3f,m.f32],m.vec3f)`(w, t) { return vec3f(0.0); }`},Ne=T.fn([re],W)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:W}),Z=new Map,We=1,J=new WeakMap;function U(n){let e=J.get(n);return e===void 0&&(e=We++,J.set(n,e)),e}var ee=new WeakMap;function ae(){let n=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:n,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:n,sampler:{type:"comparison"}},{binding:2,visibility:n,texture:{sampleType:"depth"}},{binding:3,visibility:n|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function je(n){let e=ee.get(n);if(e)return e;let t=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,i=n.createBindGroupLayout({entries:[{binding:0,visibility:t,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:Ee*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),r=n.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:t,buffer:{type:"uniform"}}]}),a=n.createBindGroupLayout({entries:ae()}),s=n.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),d=n.createPipelineLayout({bindGroupLayouts:[i,r,a]}),c=n.createPipelineLayout({bindGroupLayouts:[i,r]}),l=n.createPipelineLayout({bindGroupLayouts:[i,r,s]}),u=n.createPipelineLayout({bindGroupLayouts:[i]}),o=n.createSampler({minFilter:"linear",magFilter:"linear"}),f=n.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),p=n.createBuffer({size:j*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),v={shaderModules:new Map,sharedLayout:i,batchLayout:r,shadowLayout:a,atlasTileReadLayout:s,materialLayout:d,dirShadowLayout:c,atlasShadowLayout:l,clearLayout:u,reflectionSampler:o,shadowSampler:f,defaultAttrsBuffer:p,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,particlePipelines:new Map,pendingParticles:new Map,coreMsaa:new Map,displayLayers:new Map};return ee.set(n,v),v}function k(n,e=!1,t=!1,i=!0,r,a,s="",d,c,l=!1,u=!1){let o=!!n.ocean,f=!!n.liquid||(n.transmission??0)>0,p=n.particles?.placement,v=`
const reflectionPass: bool = ${t};
const generatedBatch: bool = ${!!(n.instances||n.particles)};
const vertexHook: bool = ${!!n.vertex};
const volumeOutput: bool = ${!!n.volume};
${Ie(!!p,a,d,c,l)}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${a?"let local = skinVertex(in, instance);":""}
  ${(a&&p?p.replaceAll("in.position","local.position").replaceAll("in.normal","local.normal"):p)??(n.instances?`
  let m = instancePlacement(instance);
  let a = m[0].xyz;
  let b = m[1].xyz;
  let c = m[2].xyz;
  let cofactors = mat3x3f(cross(b, c), cross(c, a), cross(a, b));
  let normal = normalize(cofactors * ${a?"local.normal":"in.normal"} * sign(dot(a, cofactors[0])));
  var placed = place((m * vec4f(${a?"local.position":"in.position"}, 1.0)).xyz, normal, instance);
  if (vertexHook) {
    placed.local = ${a?"local.position":"in.position"};
    placed.transform = placed.transform * m;
  }
  return placed;
`:`return place(${a?"local.position, local.normal":"in.position, in.normal"}, instance);`)}
}
${r?.declarations??""}
${r?.normalFunction??""}
fn shadeLight(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, color: vec3f, shadow: f32, roughness: f32, metalness: f32, world: vec3f) -> vec3f {
  return ${n.light?"userLight(LightInput(albedo, n, v, l, color, shadow, roughness, metalness, world))":"evalBrdf(albedo, n, v, l, roughness, metalness, color * shadow)"};
}
fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${n.vertex?"userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))":"VertexOutput(placed.world, placed.normal, in.custom)"};
}
fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${n.vertex?"materialVertex(in, placed, instanceCustom(placed.entity)).world":"placed.world"};
}
fn blendColor(color: vec4f) -> vec4f {
  ${u?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`:"let rgb = color.rgb;"}
  return ${n.alpha==="premultiplied"?"vec4f(rgb * color.a, color.a)":"vec4f(rgb, color.a)"};
}
@fragment fn shadowMask(in: ShadowVertex) {
  if (${r?.alpha??"in.alpha"} < matUniform.emissive.w) { discard; }
}
fn evalSurface(in: VertexOut, n: vec3f, view: vec3f, screen: vec2f) -> Surface {
  ${r?.orm??"let orm = vec3f(1.0);"}
  let input = SurfaceInput(
    ${r?.color??"in.color"}, in.world, in.local, ${r?.normal??"n"}, view, in.uv, in.custom,
    frame.camera.w, matUniform.pbr.x * orm.g, matUniform.pbr.y * orm.b,
    screen, in.instanceCustom, ${r?.emission??"matUniform.emissive.rgb"}, ${r?.occlusion??"1.0"}
  );
  return userSurface(input);
}
${e?Oe:""}
${e&&f?De(i):""}
${o&&e&&Ge||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
${e&&f?o?$e:n.liquid?s:Ve:Fe}
`,y=[n.vertex,n.instances?.place,n.volume,n.liquid,n.ocean,n.surface,n.light,...r?.maps.flatMap(({slot:P})=>[P?.texture,P?.sampler])??[]],h=Z.get(v)??[],b=h.find(({keys:P})=>P.every((A,q)=>A===y[q]));if(b)return b.code;let G=T.resolve({config:r?.config,externals:{Surface:W,SurfaceInput:re,LightInput:Ue,VertexInput:Be,VertexOutput:Re,...n.vertex&&{userVertex:n.vertex},...n.instances&&{instancePlacement:n.instances.place},volumeScatter:n.volume??$.volume,liquidSurface:n.liquid??$.liquid,oceanShoal:n.ocean??$.ocean,userSurface:n.surface??Ne,...n.light&&{userLight:n.light}},template:v});return h.push({keys:y,code:G}),Z.set(v,h),G}function _e(n){switch(n){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var F=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:j,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}];function N(n,e,t,i=!1,r=F){return{layout:e,vertex:{module:n,entryPoint:t===4?"atlasShadowMain":"shadowMain",buffers:r,constants:t===4?void 0:{shadowLayer:t}},fragment:i?{module:n,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function te(n){return n.colorTexture||n.ormTexture||n.normalTexture||n.emissiveTexture||n.gltf?.occlusion||n.textures?.length}var Xe=n=>n instanceof Error?n:new Error(String(n)),ie=class n{constructor(e,t,i,r){this.device=e;this.outputFormat=i;this.world=r;this.quality=t,this.msaaCount=t.msaa;let a=je(e);this.deviceCache=a,this.sharedLayout=a.sharedLayout,this.batchLayout=a.batchLayout,this.shadowLayout=a.shadowLayout,this.atlasTileReadLayout=a.atlasTileReadLayout,this.materialLayout=a.materialLayout,this.reflectionSampler=a.reflectionSampler,this.shadowSampler=a.shadowSampler,this.defaultAttrsBuffer=a.defaultAttrsBuffer,this.texturedLayouts=a.texturedLayouts,this.pipelines=a.pipelines,this.pendingPipelines=a.pendingPipelines,this.particlePipelines=a.particlePipelines,this.pendingParticles=a.pendingParticles,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:Y*Te,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*K,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:H*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:H*t.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubEvict=oe(s=>{if(s.kind==="renderTarget")this.outputs?.evict(s.id);else if(s.kind==="effect")this.effects?.evict(s.id),this.effectIds.delete(s.id);else if(s.kind==="mesh"){let d=this.meshBuffers.get(s.id);d&&(d.vertices.destroy(),d.attrs!==this.defaultAttrsBuffer&&d.attrs.destroy(),d.indices.destroy(),d.skin?.destroy(),this.meshBuffers.delete(s.id))}else if(s.kind==="material"){let d=this.materialGpus.get(s.id);d&&(d.uniform.destroy(),this.materialGpus.delete(s.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;particlePipelines;pendingParticles;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,t){this.loads++,Promise.resolve(e).then(()=>{this.disposed||le(t)},i=>{this.disposed||this.onError(Xe(i))}).finally(()=>this.loads--)}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;ocean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;loadingParticles;particlesReady=!1;effects;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;effectIds=new Set;size=[0,0];msaaCount;nativeAssetIds=new Set([x]);lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;quality;static async create(e,t){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let i=await ne(navigator.gpu);if(!i)throw new Error("No WebGPU adapter is available");let r=navigator.gpu.getPreferredCanvasFormat(),a=Le(t),s=new n(i,a,r,e);i.lost.then(c=>{c.reason!=="destroyed"&&!s.disposed&&s.onError(new Error(`WebGPU device lost: ${c.message}`))}),e.forEachReferencedAsset(c=>s.requestAsset(c)),s.reflectionsEnabled=e.count(he)>0;for(let c of e.query(X)){let{lut:l}=c.get(X);l&&s.lutIds.add(l)}let d=Array.from(s.nativeAssetIds).some(c=>S(c)?.kind==="material"&&L(c)?.value.tonemapped===!1);try{await Promise.all([(e.count(z)||e.count(ve)||e.count(ye))&&s.loadEnvironment(),e.count(ue)&&s.loadAreaLights()]);let[c]=await Promise.all([Se.create(i,r),s.prepareMaterials(),s.prepareCorePipelines(),d&&s.loadDisplayLayer(),s.lutIds.size&&s.loadTextures(),e.count(ce)&&s.loadDepthOverlay("ao"),e.count(me)&&s.loadDepthOverlay("volumetricFog")]);return s.post=c,await Promise.all([s.needsOutputs&&s.loadOutputs(),s.effectIds.size&&s.loadEffects(),e.count(de)&&s.loadLens("depthOfField"),e.count(pe)&&s.loadLens("motionBlur")]),s}catch(c){throw s.dispose(),c}}shadowEntries(){return ae()}pipelineLayout(e){let t=e.map(U).join(":"),i=this.deviceCache.pipelineLayouts.get(t);return i||(i=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(t,i)),i}createLiquidBindings(e){let t=`${e?1:0}:${this.msaaCount>1?1:0}`,i=this.deviceCache.liquidBindings.get(t);if(i)return i;let r=GPUShaderStage.FRAGMENT,a=GPUShaderStage.VERTEX|r,s=[{binding:0,visibility:r,texture:{sampleType:"float"}},{binding:1,visibility:r,sampler:{type:"filtering"}},{binding:2,visibility:r,texture:{sampleType:"float"}},{binding:3,visibility:r,texture:{sampleType:"depth",multisampled:this.msaaCount>1}}];return e&&s.push({binding:4,visibility:a,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:r,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:a,sampler:{type:"filtering"}}),i=this.device.createBindGroupLayout({entries:s}),this.deviceCache.liquidBindings.set(t,i),i}createBatchLayout(e,t){let i=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];for(let[r,a]of e.entries()){let s=GPUShaderStage.FRAGMENT|(a.slot?GPUShaderStage.VERTEX:0);i.push({binding:2+r*2,visibility:s,texture:{viewDimension:a.kind}},{binding:3+r*2,visibility:s,sampler:{type:"filtering"}})}return t&&i.push({binding:t.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:i})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:t}])=>{this.disposed||(this.textures={uploads:new e(this.device),materialTextures:t})})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}loadParticles(){return this.loadingParticles??=Promise.resolve(this.world.nativeWorld?.(6,2)).then(()=>{this.particlesReady=!0})}shaderModule(e){let t=this.deviceCache.shaderModules,i=t.get(e);return i||(i=this.device.createShaderModule({code:e}),t.set(e,i)),i}compilePipelineAsync(e,t){let i=this.pipelines.get(e);if(i)return Promise.resolve(i);let r=this.pendingPipelines.get(e);return r||(r=this.device.createRenderPipelineAsync(t()).then(a=>(this.pipelines.set(e,a),this.pendingPipelines.delete(e),a)).catch(a=>{throw this.pendingPipelines.delete(e),a}),this.pendingPipelines.set(e,r)),r}compileParticleAsync(e){let t=this.particlePipelines.get(e);if(t)return Promise.resolve(t);let i=this.pendingParticles.get(e);return i||(i=this.device.createComputePipelineAsync({layout:"auto",compute:{module:this.shaderModule(e),entryPoint:"simulate"}}).then(r=>(this.particlePipelines.set(e,r),this.pendingParticles.delete(e),r)).catch(r=>{throw this.pendingParticles.delete(e),r}),this.pendingParticles.set(e,i)),i}createSkyPipeline(e,t,i){let r=i??this.shaderModule(k({},!1,e,!1,void 0,void 0,"",t?.shader));return this.device.createRenderPipelineAsync({layout:t?this.pipelineLayout([this.sharedLayout,t.emptyLayout,t.layout]):this.deviceCache.clearLayout,vertex:{module:r,entryPoint:"skyVertex"},fragment:{module:r,entryPoint:"skyFragment",targets:[{format:V}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){return this.loadingReflectionSky??=(this.environment?this.createSkyPipeline(!0,this.environment.gpu).then(e=>{!this.disposed&&this.environment&&(this.environment.reflectionSky=e)}):(this.deviceCache.reflectionSky??=this.createSkyPipeline(!0).catch(e=>{throw this.deviceCache.reflectionSky=void 0,e})).then(e=>{this.disposed||(this.reflectionSky=e)})).catch(e=>{throw this.loadingReflectionSky=void 0,e})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let t=await e.create(this.device,this.shadowEntries());if(this.disposed){t.neutral.destroy();return}for(let a of this.world.query(z))t.textureIds.add(a.get(z).texture);let[i,r]=await Promise.all([this.createSkyPipeline(!1,t),this.reflectionsEnabled?this.createSkyPipeline(!0,t):void 0,t.textureIds.size&&this.loadTextures()]);this.disposed?t.neutral.destroy():this.environment={gpu:t,sky:i,reflectionSky:r}})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3}async prepareCorePipelines(){let e=this.deviceCache,t=()=>this.shaderModule(k({}));if(!e.coreBase){let c=t(),l=u=>this.device.createRenderPipelineAsync(N(c,e.dirShadowLayout,u));e.coreBase=Promise.all([Promise.all([0,1,2,3].map(l)),this.device.createRenderPipelineAsync(N(c,e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:c,entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule(xe),entryPoint:"assign"}})]).then(([u,o,f,p])=>({shadows:u,atlasShadow:o,atlasClear:f,cluster:p})).catch(u=>{throw e.coreBase=void 0,u})}let i=e.coreMsaa.get(this.msaaCount);if(!i){let c=t(),l=o=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:c,entryPoint:"depthClearVertex"},fragment:{module:c,entryPoint:"cameraClear",targets:[{format:V,writeMask:o?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}}),u=this.msaaCount;i=Promise.all([this.createSkyPipeline(!1,void 0,c),l(!1),l(!0)]).then(([o,f,p])=>({sky:o,clear:[f,p]})).catch(o=>{throw e.coreMsaa.delete(u),o}),e.coreMsaa.set(u,i)}let r=this.reflectionsEnabled?this.environment?.reflectionSky??(e.reflectionSky??=this.createSkyPipeline(!0).catch(c=>{throw e.reflectionSky=void 0,c})):void 0,[a,s,d]=await Promise.all([e.coreBase,i,r]);this.shadowPipelines=a.shadows,this.atlasShadowPipeline=a.atlasShadow,this.atlasClearPipeline=a.atlasClear,this.skyPipeline=this.environment?.sky??s.sky,this.reflectionSky=d,this.clearPipelines=s.clear,this.clusterPipeline=a.cluster}ensureMaterialGpu(e,t){let i=L(e);if(!i)return;let r=this.materialGpus.get(i.id),a=r?.features===this.materialFeatures?r:void 0,s=i.value;if(a?.version===i.version&&(!t||a.skin))return a;if(s.particles&&!this.particlesReady){this.load(this.loadParticles(),e);return}if(s.liquid&&!s.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),e),t&&!a?.skin?void 0:a;if(te(s)&&!this.textures)return this.load(this.loadTextures(),e),t&&!a?.skin?void 0:a;let d=this.materialFeatures,c=`${i.id}:${i.version}:${d}:${!!t}`;if(this.pendingMaterials.has(c))return t&&!a?.skin?void 0:a;let l=this.textures?.materialTextures(s),u=this.materialBatchLayout(l?.maps),o=t?this.materialBatchLayout(l?.maps,t):void 0,f=!0,p=w=>{let g=this.pipelines.get(w);return g||(f=!1),g},v=this.materialPipelines(s,l,u,p),y=t?this.materialPipelines(s,l,o,p,t):void 0,h=s.particles?r?.particles??this.particlePipelines.get(s.particles.compute):void 0;s.particles&&!h&&(f=!1);let b=w=>{let[g,B,R,C,...M]=w;if(!g)return;let E=[];for(let I of M){if(!I)return;E.push(I)}return[g,B,R,C,...E]},G=f?b(v):void 0,P=f&&y?b(y):void 0;if(f&&G&&(!t||P)){let w=this.installMaterialGpu(i,G,u,l?.maps,r?.uniform,h);if(t&&P&&o){let[g,B,R,C,...M]=P;w.skin={scene:g,reflection:B,motion:R,display:C,shadows:M,layout:o}}return w}let A=(w,g)=>this.compilePipelineAsync(w,g),q=Promise.all([Promise.all(this.materialPipelines(s,l,u,A)),t&&o?Promise.all(this.materialPipelines(s,l,o,A,t)):void 0,s.particles?this.compileParticleAsync(s.particles.compute):void 0]).then(([w,g,B])=>{if(this.disposed||L(i.id)?.version!==i.version||this.materialFeatures!==d)return;let R=this.installMaterialGpu(i,w,u,l?.maps,this.materialGpus.get(i.id)?.uniform,B);if(g&&o){let[C,M,E,I,...se]=g;R.skin={scene:C,reflection:M,motion:E,display:I,shadows:se,layout:o}}}).finally(()=>{this.pendingMaterials.delete(c)});return this.pendingMaterials.set(c,q),this.load(q,e),t&&!a?.skin?void 0:a}async prepareMaterials(){await Promise.all(Array.from(this.nativeAssetIds,async e=>{if(S(e)?.kind!=="material")return;let t=L(e);if(!t||t.id!==e)return;t.value.particles&&await this.loadParticles(),te(t.value)&&await this.loadTextures(),t.value.liquid&&!t.value.ocean&&await this.loadLiquidShade();let i=this.textures?.materialTextures(t.value),r=this.materialBatchLayout(i?.maps),[a,s]=await Promise.all([Promise.all(this.materialPipelines(t.value,i,r,(d,c)=>this.compilePipelineAsync(d,c))),t.value.particles?this.compileParticleAsync(t.value.particles.compute):void 0]);L(e)?.version===t.version&&this.installMaterialGpu(t,a,r,i?.maps,void 0,s)}))}materialBatchLayout(e=[],t){if(!e.length&&!t)return;let i=[t?"skin":"",...e.map(({kind:a,slot:s})=>s?`${a}+`:a)].join("/"),r=this.texturedLayouts.get(i);return r||this.texturedLayouts.set(i,r=this.createBatchLayout(e,t)),r}materialPipelines(e,t,i,r,a){let s=e.particles?[...F,a?.skinVertexLayout??null,e.particles.layout]:a?[...F,a.skinVertexLayout]:F,d=this.environment?.gpu,c=(f,p=!1)=>{let v=!f&&(!!e.liquid||e.transmission>0),y=k(e,v,f,this.msaaCount>1,t,a,this.liquidShade,d?.shader,this.areaLight,!1,p);v&&e.ocean&&!this.oceanSurface&&(this.oceanSurface=be(this.device,this.createLiquidBindings(!0)));let h=v&&(e.ocean?this.oceanSurface?.gpu.layout:this.liquidBindings),b=[e.alpha,e.shading,f,p,e.liquid,e.depthWrite,e.doubleSided,f?1:this.msaaCount,U(i??this.batchLayout),U(d?.layout??this.shadowLayout),h?U(h):0,y].join("/");return r(b,()=>{let G=i||h||d?this.pipelineLayout([this.sharedLayout,i??this.batchLayout,d?.layout??this.shadowLayout,...h?[h]:[]]):this.materialLayout,P=this.shaderModule(y);return{layout:G,vertex:{module:P,entryPoint:"vertexMain",buffers:s},fragment:{module:P,entryPoint:e.shading==="lit"?"litMain":"unlitMain",targets:[{format:p?ze:V,blend:_e(e.alpha)}]},primitive:{topology:"triangle-list",cullMode:e.doubleSided?"none":"back",frontFace:f?"cw":"ccw"},depthStencil:{format:"depth32float",depthWriteEnabled:e.depthWrite,depthCompare:"less"},multisample:{count:f?1:this.msaaCount}}})},l=(e.alpha==="opaque"||e.alpha==="mask")&&e.transmission===0,u=this.effects?.postPipelines.motion,o;if(u&&l&&e.depthWrite){let f=k(e,!1,!1,!1,t,a,"",void 0,void 0,!0);o=r(`motion/${e.doubleSided}/${this.msaaCount}/${U(i??this.batchLayout)}/${f}`,()=>u.material(f,this.sharedLayout,i??this.batchLayout,s,e.doubleSided,this.msaaCount))}return[c(!1),this.reflectionsEnabled&&l&&!e.liquid?c(!0):void 0,o,e.tonemapped?void 0:c(!1,!0),...e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||a)?this.materialShadows(e,t,i,r,s,a):[]]}materialShadows(e,t,i,r,a,s){let d=k(e,!1,!1,!1,t,s),c,l=i??this.batchLayout,u=i?this.pipelineLayout([this.sharedLayout,l]):this.deviceCache.dirShadowLayout,o=i?this.pipelineLayout([this.sharedLayout,l,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,f=U(l);return[0,1,2,3,4].map(p=>r(`shadow/${e.alpha}/${p}/${f}/${d}`,()=>N(c??=this.shaderModule(d),p===4?o:u,p,e.alpha==="mask",a)))}installMaterialGpu(e,[t,i,r,a,...s],d,c,l=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),u){let o=e.value;this.writeMaterialUniform(l,o);let f={version:e.version,features:this.materialFeatures,uniform:l,scenePipeline:t,reflectionPipeline:i,motion:r,displayPipeline:a,shadowVariants:s,layout:d,maps:c,particles:o.particles?u??this.materialGpus.get(e.id)?.particles:void 0,alpha:o.alpha,liquid:!!o.liquid||o.transmission>0,ocean:!!o.ocean,sort:o.sort};return this.materialGpus.set(e.id,f),f}writeMaterialUniform(e,t){let i=new Float32Array(28);i[0]=t.color[0],i[1]=t.color[1],i[2]=t.color[2],i[3]=t.color[3],i[4]=t.emissive[0],i[5]=t.emissive[1],i[6]=t.emissive[2],i[7]=t.alphaCutoff,i[8]=t.roughness,i[9]=t.metalness,i[10]=t.alpha==="mask"?1:0,i[11]=t.alpha==="multiply"?1:0,i[12]=t.normalScale??1,i[13]=t.gltf?.strength??1,i[14]=t.clearcoatRoughness,i[16]=t.transmission,i[17]=t.ior,i[18]=t.thickness,i[19]=t.clearcoat,i[20]=t.attenuationColor[0],i[21]=t.attenuationColor[1],i[22]=t.attenuationColor[2],i[23]=Number.isFinite(t.attenuationDistance)?t.attenuationDistance:0,i[24]=((t.ior-1)/(t.ior+1))**2*t.specular,i[25]=t.environmentIntensity,i[26]=t.specular,this.device.queue.writeBuffer(e,0,i)}ensureMeshGpu(e){if(!S(e))return;let i=fe.resolve(e);if(!i)return;let r=i.value,a=this.meshBuffers.get(i.id),s=a?.version===i.record.version?a:void 0,d=r.skin&&Pe.animated?.has(this.world);if(s&&(!d||s.skin))return s;d&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(h=>{this.disposed||(this.skinGpu=h)}),this.load(this.loadingSkinGpu,x));let c=d&&r.skin?this.skinGpu?.skinBuffer(this.device,r.skin,r.vertices.length/9):void 0;if(s)return s.skin=c,_(i.id,i.record.gpu+(c?.size??0)),s;let l=this.device.createBuffer({size:Math.max(36,r.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(l,0,r.vertices);let u=this.device.createBuffer({size:Math.max(4,r.indices.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(u,0,r.indices);let o=ke(r),f=this.defaultAttrsBuffer,p=0;o&&(f=this.device.createBuffer({size:Math.max(j,o.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(f,0,o),p=o.byteLength);let v=r.vertices.byteLength+r.indices.byteLength+p+(c?.size??0),y={vertices:l,attrs:f,indices:u,count:r.indices.length,radius:r.radius,skin:c,version:i.record.version};return this.meshBuffers.set(i.id,y),_(i.id,v),y}requestAsset(e){let t=S(e)?.kind;return t==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.post&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):t!=="mesh"&&t!=="material"&&t!=="renderTarget"||this.nativeAssetIds.has(e)?!1:(this.nativeAssetIds.add(e),t==="renderTarget"&&(this.needsOutputs=!0,this.post&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1)]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount))})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:t})=>t(this.device,this.msaaCount)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:t})=>t(this.device,this.msaaCount,k({}),this.sharedLayout,this.shadowLayout))]).then(([,t])=>{this.disposed?t.uniform.destroy():this.depthOverlays[e]=t})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),this.world.nativeWorld?.(6,1)]).then(async([{EffectGpu:e}])=>{if(this.disposed)return;let t=await e.create(this.device,this.post,this.outputFormat,this.msaaCount>1);this.disposed||(this.effects=t,await Promise.all([t.prepare(this.effectIds),t.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let t=this.effects;!t||this.disposed||(e==="depthOfField"?await t.loadDepthOfField():t.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:i})=>i(this.device,t)))})}requestNativeAssets(e){let t=!1;for(let i of e)if(i===0&&this.oceanSurface){let r=this.oceanSurface.gpu;this.load(new Promise(a=>queueMicrotask(a)).then(()=>Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)])).then(([{OceanWaves:a}])=>a.create(this.device,r)).then(a=>{this.disposed?a.dispose():this.ocean=a}),x)}else if(i===1||i===4){let r=i===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(r),x)}else if(i===2)this.load(this.loadEnvironment(),x);else if(i===3)this.load(this.loadAreaLights(),x);else if(i===5||i===6){let r=i===5?"depthOfField":"motionBlur";this.load(this.loadLens(r),x)}else if(i===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),x);else if(S(i)?.kind==="texture"){let r=this.environment?.gpu;if(r){for(let a of this.world.query(z))if(a.get(z).texture===i){r.textureIds.has(i)||(r.textureIds.add(i),this.textures||this.load(this.loadTextures(),i),t=!0);break}if(r.textureIds.has(i))continue}if(this.lutIds.has(i))continue;this.lutIds.add(i),this.textures||this.load(this.loadTextures(),i),t=!0}else this.requestAsset(i)&&(t=!0);return t}nativeAssets(){let e=[];for(let l of this.nativeAssetIds){let u=S(l);if(u||this.nativeAssetIds.delete(l),u?.kind!=="mesh")continue;let o=this.ensureMeshGpu(l);o&&e.push({id:l,vertices:o.vertices,attrs:o.attrs,indices:o.indices,count:o.count,radius:o.radius,skin:o.skin})}let t=[],i=this.textures?.uploads,r=e.some(l=>l.skin)?this.skinGpu:void 0;for(let l of this.nativeAssetIds){if(S(l)?.kind!=="material")continue;let u=L(l);if(!u)continue;let o=this.ensureMaterialGpu(u.id,r),f=u.value;if(!o)continue;let p=(o.alpha==="opaque"||o.alpha==="mask")&&!o.liquid,v={id:l,opaque:p,liquid:o.liquid,ocean:o.ocean,depthWrite:f.depthWrite,shadows:p,displaced:!!f.vertex,defaultMaterial:l===x,sort:o.sort,scene:o.scenePipeline,reflection:o.reflectionPipeline,motion:o.motion,display:o.displayPipeline,shadowVariants:o.shadowVariants,skin:r&&o.skin,uniform:o.uniform,layout:o.layout,particles:o.particles,maps:i&&o.maps?.map(y=>{let h=S(y.id)?.kind==="renderTarget"?y.id:0;h&&this.requestAsset(h);let{view:b,sampler:G}=i.get(y,h!==0);return{view:b,sampler:G,target:h}})};t.push(v)}e.sort((l,u)=>l.id-u.id);let a=l=>l.opaque?0:l.liquid?1:2;t.sort((l,u)=>a(l)-a(u)||l.sort-u.sort||l.id-u.id);let s=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},d=[];if(i)for(let l of this.lutIds){let{view:u,sampler:o}=i.get({id:l,kind:"3d",srgb:!1});S(l)?.state==="ready"&&d.push({id:l,group:this.post.lutGroup(u,o)})}let c=this.effects?.assets(this.effectIds,i,l=>this.requestAsset(l),(l,u)=>this.load(l,u));return t.some(l=>l.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),x),{meshes:e,materials:t,skinned:!!r,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:s,luts:d,...this.depthOverlays,effects:c,effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(i),sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,t=this.outputFormat,i=e.displayLayers.get(t);if(!i){let r=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),a={srcFactor:"one",dstFactor:"one-minus-src-alpha"};i=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:r,entryPoint:"cover"},fragment:{module:r,entryPoint:"over",targets:[{format:t,blend:{color:a,alpha:a}}]}}).catch(s=>{throw e.displayLayers.delete(t),s}),e.displayLayers.set(t,i)}return i.then(r=>{this.disposed||(this.displayLayer=r)}).catch(r=>{throw this.loadingDisplayLayer=void 0,r})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:K,maxBatches:this.maxBatches,frameStride:Y,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,...this.nativeAssets()}}nativeTargets(e,t){return(!this.backing||this.size[0]!==e||this.size[1]!==t)&&(this.size=[e,t],this.backing=this.post.createTargets(e,t,this.msaaCount)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}dispose(){this.disposed=!0,this.unsubEvict(),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())e.vertices.destroy(),e.attrs!==this.defaultAttrsBuffer&&e.attrs.destroy(),e.indices.destroy(),e.skin?.destroy();for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{ie as Renderer,Xe as asError};
