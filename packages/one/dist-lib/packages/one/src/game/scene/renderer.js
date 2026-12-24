import T from"typegpu";import*as y from"typegpu/data";import{gpuDevice as ne}from"../../platform/gpuDevice.js";import{markUploaded as X,onAssetEvict as oe,recordOf as U,scheduleNotify as le,touchAsset as ce}from"../assets.js";import{referencedAsset as ue}from"../world.js";import{AmbientOcclusion as de,AreaLight as fe,Camera as F,ColorGrade as H,DepthOfField as pe,meshStore as he,MotionBlur as me,OrthographicCamera as ve,PerspectiveCamera as ye,PlanarReflection as ge,renderMaterial as I,standard as b,VolumetricFog as Pe}from"./components.js";import{firstCompute as we}from"./compute.js";import{Atmosphere as xe,ReflectionProbe as be,Skybox as z}from"./environment.js";import{fogWGSL as Se}from"./fog.js";import{sceneHooks as Ge}from"./input.js";import{CLUSTER_COUNT as K,CLUSTER_X as E,CLUSTER_Y as O,CLUSTER_Z as Le,clusterShader as Ue}from"./lighting.js";import{createOceanSurface as ke,spectralSurface as Be}from"./oceanSurface.js";import{PostStack as Re,resolveHdrFormat as Ce}from"./post.js";import{resolveQuality as Me}from"./quality.js";import{attributeStride as _,LightInput as ze,packVertexAttributes as Te,Surface as V,SurfaceInput as ae,VertexInput as qe,VertexOutput as Ae}from"./surface.js";import{unrollLoops as Ee}from"./unrollLoops.js";import{billboardBit as Ie,entityIndexMask as Fe}from"./visibility.js";var Y="rgba8unorm",Z=256,Q=1024,Oe=64,J=268435456,$e=536870912,De=4,Ve=196,We=(s,e,t,i,r,n=!1)=>`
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
  dirLights: array<DirLight, ${De}>,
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
  pbr: vec4f,          // roughness, metalness, surface index, multiply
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

${i??""}
${r??""}

struct VertexIn {
  @location(0) position: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,
  ${t?.skinInputs??""}
}
${e?`var<private> particle: ${e};`:""}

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
  let e = entry & ${Fe}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${Ie}u) != 0u) {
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

${t?.skinShader??""}

${n?"fn geometryVertex(in: VertexIn, instance: u32)":"@vertex fn vertexMain(in: VertexIn, @builtin(instance_index) instance: u32)"} -> VertexOut {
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
  ${e?"if (particle.positionSize.w <= 0.0) { out.clip = vec4f(2.0, 2.0, 2.0, 1.0); }":""}
  out.world = world;
  out.normal = vertex.normal;
  let entTint = select(vec4f(tint[e * 4u], tint[e * 4u + 1u], tint[e * 4u + 2u], tint[e * 4u + 3u]), vec4f(1.0), generatedBatch);
  out.color = vec4f(in.color, 1.0 - in.oneMinusAlpha) * entTint * matUniform.color ${e?"* particle.color":""};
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
  return ShadowVertex(${e?"select(clip, vec4f(2.0, 2.0, 2.0, 1.0), particle.positionSize.w <= 0.0)":"clip"},
    in.uv, in.uv1, (1.0 - in.oneMinusAlpha) * select(tint[entity * 4u + 3u], 1.0, generatedBatch) * matUniform.color.a ${e?"* particle.color.a":""});
}

@vertex fn shadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let clip = frame.cascadeMats[shadowLayer] * vec4f(shadowPosition(in, placed), 1.0);
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${J}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${J}u) != 0u || (layers & frame.casterMask) == 0u;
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

fn skyWeights(y: vec3f) -> vec2f {
  let ground = sqrt(clamp(-y, vec3f(0.0), vec3f(1.0)));
  let sky = smoothstep(vec3f(0.0), vec3f(0.68), y);
  return vec2f(dot(ground, vec3f(1.0)), dot(sky, vec3f(1.0)));
}

fn skyColor(w: vec2f) -> vec3f {
  let horizon = frame.skyHorizon.rgb;
  return horizon + w.x * (frame.skyGround.rgb - horizon) + w.y * (frame.skyZenith.rgb - horizon);
}

fn skyRing(y: f32, offsets: vec3f, angle: f32) -> vec2f {
  let center = vec3f(y * cos(angle));
  let delta = offsets * sin(angle);
  return skyWeights(center + delta) + skyWeights(center - delta);
}

fn filteredSky(d: vec3f, spread: f32) -> vec3f {
  let center = skyWeights(vec3f(d.y, 0.0, 0.0));
  ${i?`
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    return environmentSky(d, skyColor(center), spread);
  }
  `:""}
  let t = normalize(cross(d, select(vec3f(0.0, 1.0, 0.0), vec3f(1.0, 0.0, 0.0), abs(d.y) > 0.9)));
  let b = cross(d, t);
  // the gradient only varies with height. pair opposite taps of each hexagon.
  let s = 0.8660254;
  let inner = vec3f(s * t.y + 0.5 * b.y, b.y, 0.5 * b.y - s * t.y);
  let outer = vec3f(0.5 * t.y + s * b.y, s * b.y - 0.5 * t.y, t.y);
  let a = cos(spread * 0.5);
  let c = cos(spread);
  let weights = center + skyRing(d.y, inner, spread * 0.5) * a + skyRing(d.y, outer, spread) * c;
  return skyColor(weights / (1.0 + 6.0 * (a + c)));
}

fn envLight(d: vec3f, spread: f32, world: vec3f) -> vec3f {
  ${i?`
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
  // the loop only picks the cascade: filter taps inside a loop webkit keeps rolled ran at half rate.
  var layer = count;
  var uv = vec2f(0.0);
  var z = 0.0;
  for (var index = 0u; index < count; index++) {
    let p = frame.cascadeMats[index] * vec4f(world + normal * normalOffset, 1.0);
    let ndc = p.xyz / p.w;
    let at = vec2f(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
    let margin = select(texel * 2.0, 0.0, index + 1u == count);
    if (any(at < vec2f(margin)) || any(at > vec2f(1.0 - margin)) || ndc.z < 0.0 || ndc.z > 1.0) { continue; }
    layer = index;
    uv = at;
    z = ndc.z - bias;
    break;
  }
  if (layer == count) { return 1.0; }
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
  let cz = u32(zNorm * f32(${Le}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${E})), ${E-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${O})), ${O-1}u);
  return cx + cy * ${E}u + cz * ${E*O}u;
}

${Se}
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
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
  if (matUniform.pbr.w > 0.5) { return vec4f(surf.color.rgb * surf.color.a, surf.color.a); }

  transmissionBase = surf.color.rgb;
  transmissionRoughness = surf.roughness;
  let albedo = surf.color.rgb * (1.0 - matUniform.layers.x);
  let roughness = filteredRoughness(clamp(surf.roughness, 0.04, 1.0), normalKernel);
  let coat = ${s.clearcoat?"matUniform.layers.w":"0.0"};
  let coatRoughness = filteredRoughness(clamp(matUniform.mapParams.z, 0.04, 1.0), normalKernel);
  var coated = vec3f(0.0);
  let metalness = clamp(surf.metalness, 0.0, 1.0);
  let receivesShadow = (in.entityFlags & ${$e}u) == 0u;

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
    ${s.light?"if (dl.dirIlluminance.w <= 0.0) { continue; }":"if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }"}
    var shadow = 1.0;
    if (i == 0u && receivesShadow) {
      shadow = sampleDirectionalShadow(in.world, sn);
    }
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
      ${r?`if (light.outerKindShadowLayers.y >= 2u) {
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
      ${s.light?"if (light.colorIntensity.w <= 0.0) { continue; }":"if (light.colorIntensity.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }"}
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
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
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
  return ${i?"environmentSky(ray, col, 0.0)":"col"} * skyScale;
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
`,Ne=`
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
`,je=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,_e=s=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${s?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,Xe=`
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
`,He=`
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
`,$={volume:T.fn([y.vec4f,y.vec3f,y.vec3f,y.f32],y.vec4f)`(c, p, r, t) { return c; }`,liquid:T.fn([y.vec4f,y.vec3f,y.vec3f,y.vec3f,y.f32,y.f32],y.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:T.fn([y.vec3f,y.f32],y.vec3f)`(w, t) { return vec3f(0.0); }`},Ke=T.fn([ae],V)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:V}),ee=new Map,Ye=1,te=new WeakMap;function B(s){let e=te.get(s);return e===void 0&&(e=Ye++,te.set(s,e)),e}var W=class extends WeakMap{byCode=new Map;collect(e){let t=[],i=new Map;for(let r of e){if(U(r)?.kind!=="material")continue;let n=I(r);if(!n)continue;t.push({id:r,asset:n});let a=n.value;if(!a.surface||this.has(a)||a.shading!=="lit"||a.alpha!=="opaque"||a.doubleSided||!a.depthWrite||!a.tonemapped||a.clearcoat||a.volume||a.liquid||a.ocean||a.vertex||a.instances||a.particles||j(a))continue;let d=k(a),o=this.byCode.get(d);if(!o){let f=i.get(a.light);f?(f.second=a.surface,i.delete(a.light),o={pair:f,index:1}):(o={pair:{first:a.surface},index:0},i.set(a.light,o.pair)),this.byCode.set(d,o)}this.set(a,o)}return t}},ie=new WeakMap;function se(){let s=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:s,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:s,sampler:{type:"comparison"}},{binding:2,visibility:s,texture:{sampleType:"depth"}},{binding:3,visibility:s|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function Ze(s){let e=ie.get(s);if(e)return e;let t=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,i=s.createBindGroupLayout({entries:[{binding:0,visibility:t,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:Ve*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),r=s.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:t,buffer:{type:"uniform"}}]}),n=s.createBindGroupLayout({entries:se()}),a=s.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),d=s.createPipelineLayout({bindGroupLayouts:[i,r,n]}),o=s.createPipelineLayout({bindGroupLayouts:[i,r]}),f=s.createPipelineLayout({bindGroupLayouts:[i,r,a]}),c=s.createPipelineLayout({bindGroupLayouts:[i]}),u=s.createSampler({minFilter:"linear",magFilter:"linear"}),l=s.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),p=s.createBuffer({size:_*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),h={renderers:new Set,surfaces:new W,shaderModules:new Map,sharedLayout:i,batchLayout:r,shadowLayout:n,atlasTileReadLayout:a,materialLayout:d,dirShadowLayout:o,atlasShadowLayout:f,clearLayout:c,reflectionSampler:u,shadowSampler:l,defaultAttrsBuffer:p,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,coreMsaa:new Map,reflectionSky:new Map,displayLayers:new Map};return s.lost.then(v=>{if(v.reason!=="destroyed")for(let g of h.renderers)g.onError(new Error(`WebGPU device lost: ${v.message}`))}),ie.set(s,h),h}function k(s,e=!1,t=!1,i=!0,r,n,a="",d,o,f=!1,c=!1,u){let l=!!s.ocean,p=!!s.liquid||(s.transmission??0)>0,h=s.particles&&r?r.maps.length-1:-1,v=h<0?void 0:`particle = data${h}[instance];${s.particles?.placement}`,g=u?.first??s.surface,w=`
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${s.alpha==="mask"};
const reflectionPass: bool = ${t};
const generatedBatch: bool = ${!!(s.instances||s.particles)};
const vertexHook: bool = ${!!s.vertex};
const volumeOutput: bool = ${!!s.volume};
${We(s,h<0?void 0:`Element${h}`,n,d,o,f)}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${n?"let local = skinVertex(in, instance);":""}
  ${(n&&v?v.replaceAll("in.position","local.position").replaceAll("in.normal","local.normal"):v)??(s.instances?`
  let m = instancePlacement(instance);
  let a = m[0].xyz;
  let b = m[1].xyz;
  let c = m[2].xyz;
  let cofactors = mat3x3f(cross(b, c), cross(c, a), cross(a, b));
  let normal = normalize(cofactors * ${n?"local.normal":"in.normal"} * sign(dot(a, cofactors[0])));
  var placed = place((m * vec4f(${n?"local.position":"in.position"}, 1.0)).xyz, normal, instance);
  if (vertexHook) {
    placed.local = ${n?"local.position":"in.position"};
    placed.transform = placed.transform * m;
  }
  return placed;
`:`return place(${n?"local.position, local.normal":"in.position, in.normal"}, instance);`)}
}
${r?.declarations??""}
${r?.normalFunction??""}
fn shadeLight(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, color: vec3f, shadow: f32, roughness: f32, metalness: f32, world: vec3f) -> vec3f {
  return ${s.light?"userLight(LightInput(albedo, n, v, l, color, shadow, roughness, metalness, world))":"evalBrdf(albedo, n, v, l, roughness, metalness, color * shadow)"};
}
fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${s.vertex?"userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))":"VertexOutput(placed.world, placed.normal, in.custom)"};
}
fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${s.vertex?"materialVertex(in, placed, instanceCustom(placed.entity)).world":"placed.world"};
}
fn blendColor(color: vec4f) -> vec4f {
  ${c?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`:"let rgb = clamp(color.rgb, vec3f(0.0), vec3f(64512.0));"}
  return ${s.alpha==="premultiplied"?"vec4f(rgb * color.a, color.a)":"vec4f(rgb, color.a)"};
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
  ${u?.second?"if (matUniform.pbr.z == 1.0) { return secondSurface(input); }":""}
  return userSurface(input);
}
${e?Ne:""}
${e&&p?_e(i):""}
${l&&e&&Be||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
${e&&p?l?He:s.liquid?a:Xe:je}
`,x=[s.vertex,s.instances?.place,s.volume,s.liquid,s.ocean,g,u?.second,s.light,...r?.maps.flatMap(m=>m.kind==="buffer"?[m.data.data]:[m.slot?.texture,m.slot?.sampler])??[]],S=ee.get(w)??[],R=S.find(({keys:m})=>m.every((G,L)=>G===x[L]));if(R)return R.code;let P=T.resolve({config:r?.config,externals:{...r?.externals,Surface:V,SurfaceInput:ae,LightInput:ze,VertexInput:qe,VertexOutput:Ae,...s.vertex&&{userVertex:s.vertex},...s.instances&&{instancePlacement:s.instances.place},volumeScatter:s.volume??$.volume,liquidSurface:s.liquid??$.liquid,oceanShoal:s.ocean??$.ocean,userSurface:g??Ke,...u?.second&&{secondSurface:u.second},...s.light&&{userLight:s.light}},template:w});return S.push({keys:x,code:P}),ee.set(w,S),P}function Qe(s){switch(s){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var N=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:_,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}];function D(s,e,t,i=!1,r=N){return{layout:e,vertex:{module:s,entryPoint:t===4?"atlasShadowMain":"shadowMain",buffers:r,constants:t===4?void 0:{shadowLayer:t}},fragment:i?{module:s,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:t===4?"depth32float":"depth16unorm",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function j(s){return s.colorTexture||s.ormTexture||s.normalTexture||s.emissiveTexture||s.gltf?.occlusion||s.textures?.length||s.buffers?.length||s.particles}var Je=s=>s instanceof Error?s:new Error(String(s)),re=class s{constructor(e,t,i,r,n){this.device=e;this.outputFormat=i;this.sceneFormat=r;this.world=n;this.quality=t,this.msaaCount=t.msaa;let a=Ze(e);this.deviceCache=a,this.sharedLayout=a.sharedLayout,this.batchLayout=a.batchLayout,this.shadowLayout=a.shadowLayout,this.atlasTileReadLayout=a.atlasTileReadLayout,this.materialLayout=a.materialLayout,this.reflectionSampler=a.reflectionSampler,this.shadowSampler=a.shadowSampler,this.defaultAttrsBuffer=a.defaultAttrsBuffer,this.texturedLayouts=a.texturedLayouts,this.pipelines=a.pipelines,this.pendingPipelines=a.pendingPipelines,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:Q*Oe,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*Z,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:K*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:K*t.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubAsset=this.world.listen(ue,d=>{this.requestAsset(d)&&le()}),this.unsubEvict=oe(d=>{if(d.kind==="renderTarget")this.outputs?.evict(d.id);else if(d.kind==="compute")this.computes?.evict(d.id);else if(d.kind==="buffer")import("./bufferGpu.js").then(({dropGpuBuffer:o})=>o(this.device,d.id));else if(d.kind==="effect")this.effects?.evict(d.id),this.effectIds.delete(d.id);else if(d.kind==="mesh"){let o=this.meshBuffers.get(d.id);o&&(o.vertices.destroy(),o.attrs!==this.defaultAttrsBuffer&&o.attrs.destroy(),o.indices.destroy(),o.skin?.destroy(),this.meshBuffers.delete(d.id))}else if(d.kind==="material"){let o=this.materialGpus.get(d.id);o&&(o.uniform.destroy(),this.materialGpus.delete(d.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,t){this.loads++,Promise.resolve(e).then(()=>{this.disposed||ce(t)},i=>{this.disposed||this.onError(Je(i))}).finally(()=>this.loads--)}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;loadingPost;ocean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;effects;computes;loadingComputes;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;effectIds=new Set;size=[0,0];msaaCount;nativeAssetIds=new Set([b]);lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;unsubAsset;quality;static async requestDevice(){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let e=await ne(navigator.gpu);if(!e)throw new Error("No WebGPU adapter is available");return e}static async create(e,t,i){let r=navigator.gpu.getPreferredCanvasFormat(),n=Me(i),a=e.count(F)>0||e.count(ye)>0||e.count(ve)>0;if(a)for(let f of e.query(F)){let c=f.get(F);if(c.clear==="color"&&c.clearColor.w<1){a=!1;break}}let d=Ce(t,a),o=new s(t,n,r,d,e);o.deviceCache.renderers.add(o);try{e.forEachReferencedAsset(l=>o.requestAsset(l)),o.reflectionsEnabled=e.count(ge)>0;for(let l of e.query(H)){let{lut:p}=l.get(H);p&&o.lutIds.add(p)}let f=Array.from(o.nativeAssetIds).some(l=>U(l)?.kind==="material"&&I(l)?.value.tonemapped===!1),c=Promise.all([(e.count(z)||e.count(xe)||e.count(be))&&o.loadEnvironment(),e.count(fe)&&o.loadAreaLights()]);o.loadingPost=Re.create(t,r,d).then(l=>{if(o.disposed)return l.dispose();o.post=l});let u=e.count(me)&&o.loadLens("motionBlur");return await Promise.all([o.loadingPost,o.needsOutputs&&o.loadOutputs(),o.effectIds.size&&o.loadEffects(),e.count(pe)&&o.loadLens("depthOfField"),c.then(()=>o.prepareCorePipelines()),Promise.all([c,u]).then(()=>o.prepareMaterials()),f&&o.loadDisplayLayer(),o.lutIds.size&&o.loadTextures(),e.count(de)&&o.loadDepthOverlay("ao"),e.count(Pe)&&o.loadDepthOverlay("volumetricFog")]),o}catch(f){throw o.dispose(),f}}shadowEntries(){return se()}pipelineLayout(e){let t=e.map(B).join(":"),i=this.deviceCache.pipelineLayouts.get(t);return i||(i=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(t,i)),i}createLiquidBindings(e){let t=`${e?1:0}:${this.msaaCount>1?1:0}`,i=this.deviceCache.liquidBindings.get(t);if(i)return i;let r=GPUShaderStage.FRAGMENT,n=GPUShaderStage.VERTEX|r,a=[{binding:0,visibility:r,texture:{sampleType:"float"}},{binding:1,visibility:r,sampler:{type:"filtering"}},{binding:2,visibility:r,texture:{sampleType:"float"}},{binding:3,visibility:r,texture:{sampleType:"depth",multisampled:this.msaaCount>1}}];return e&&a.push({binding:4,visibility:n,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:r,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:n,sampler:{type:"filtering"}}),i=this.device.createBindGroupLayout({entries:a}),this.deviceCache.liquidBindings.set(t,i),i}createBatchLayout(e,t){let i=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];return e.length&&i.push(...this.textures.materialLayoutEntries(e)),t&&i.push({binding:t.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:i})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:t,materialLayoutEntries:i}])=>{this.disposed||(this.textures={uploads:new e(this.device),materialTextures:t,materialLayoutEntries:i})})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}shaderModule(e){let t=this.deviceCache.shaderModules,i=t.get(e);return i||(i=this.device.createShaderModule({code:Ee(e)}),t.set(e,i)),i}compilePipelineAsync(e,t){let i=this.pipelines.get(e);if(i)return Promise.resolve(i);let r=this.pendingPipelines.get(e);return r||(r=this.device.createRenderPipelineAsync(t()).then(n=>(this.pipelines.set(e,n),this.pendingPipelines.delete(e),n)).catch(n=>{throw this.pendingPipelines.delete(e),n}),this.pendingPipelines.set(e,r)),r}createSkyPipeline(e,t,i){let r=i??this.shaderModule(k({},!1,e,!1,void 0,void 0,"",t?.shader));return this.device.createRenderPipelineAsync({layout:t?this.pipelineLayout([this.sharedLayout,t.emptyLayout,t.layout]):this.deviceCache.clearLayout,vertex:{module:r,entryPoint:"skyVertex"},fragment:{module:r,entryPoint:"skyFragment",targets:[{format:this.sceneFormat}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){let e=()=>{let t=this.deviceCache.reflectionSky.get(this.sceneFormat);return t||(t=this.createSkyPipeline(!0).catch(i=>{throw this.deviceCache.reflectionSky.delete(this.sceneFormat),i}),this.deviceCache.reflectionSky.set(this.sceneFormat,t)),t};return this.loadingReflectionSky??=(this.environment?this.createSkyPipeline(!0,this.environment.gpu).then(t=>{!this.disposed&&this.environment&&(this.environment.reflectionSky=t)}):e().then(t=>{this.disposed||(this.reflectionSky=t)})).catch(t=>{throw this.loadingReflectionSky=void 0,t})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let t=await e.create(this.device,this.shadowEntries(),this.sceneFormat);if(this.disposed){t.neutral.destroy();return}for(let n of this.world.query(z))t.textureIds.add(n.get(z).texture);let[i,r]=await Promise.all([this.createSkyPipeline(!1,t),this.reflectionsEnabled?this.createSkyPipeline(!0,t):void 0,t.textureIds.size&&this.loadTextures()]);this.disposed?t.neutral.destroy():this.environment={gpu:t,sky:i,reflectionSky:r}})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3}async prepareCorePipelines(){let e=this.deviceCache,t=()=>this.shaderModule(k({}));if(!e.coreBase){let f=t(),c=u=>this.device.createRenderPipelineAsync(D(f,e.dirShadowLayout,u));e.coreBase=Promise.all([Promise.all([0,1,2,3].map(c)),this.device.createRenderPipelineAsync(D(f,e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:f,entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule(Ue),entryPoint:"assign"}})]).then(([u,l,p,h])=>({shadows:u,atlasShadow:l,atlasClear:p,cluster:h})).catch(u=>{throw e.coreBase=void 0,u})}let i=`${this.msaaCount}:${this.sceneFormat}`,r=e.coreMsaa.get(i);if(!r){let f=t(),c=u=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:f,entryPoint:"depthClearVertex"},fragment:{module:f,entryPoint:"cameraClear",targets:[{format:this.sceneFormat,writeMask:u?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}});r=Promise.all([this.createSkyPipeline(!1,void 0,f),c(!1),c(!0)]).then(([u,l,p])=>({sky:u,clear:[l,p]})).catch(u=>{throw e.coreMsaa.delete(i),u}),e.coreMsaa.set(i,r)}let n;this.reflectionsEnabled&&(this.environment?.reflectionSky?n=Promise.resolve(this.environment.reflectionSky):(n=e.reflectionSky.get(this.sceneFormat),n||(n=this.createSkyPipeline(!0).catch(f=>{throw e.reflectionSky.delete(this.sceneFormat),f}),e.reflectionSky.set(this.sceneFormat,n))));let[a,d,o]=await Promise.all([e.coreBase,r,n]);this.shadowPipelines=a.shadows,this.atlasShadowPipeline=a.atlasShadow,this.atlasClearPipeline=a.atlasClear,this.skyPipeline=this.environment?.sky??d.sky,this.reflectionSky=o,this.clearPipelines=d.clear,this.clusterPipeline=a.cluster}ensureMaterialGpu(e,t){let{id:i,value:r}=e,n=this.materialGpus.get(i),a=n?.features===this.materialFeatures?n:void 0;if(a?.version===e.version&&(!t||a.skin))return a;if(r.liquid&&!r.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),i),t&&!a?.skin?void 0:a;if(j(r)&&!this.textures)return this.load(this.loadTextures(),i),t&&!a?.skin?void 0:a;let d=this.materialFeatures,o=`${i}:${e.version}:${d}:${!!t}`;if(this.pendingMaterials.has(o))return t&&!a?.skin?void 0:a;let f=this.textures?.materialTextures(r),c=this.materialBatchLayout(f?.maps),u=t?this.materialBatchLayout(f?.maps,t):void 0,l=!0,p=P=>{let m=this.pipelines.get(P);return m||(l=!1),m},h=this.materialPipelines(r,f,c,p),v=t?this.materialPipelines(r,f,u,p,t):void 0,g=P=>{let[m,G,L,C,...M]=P;if(!m)return;let q=[];for(let A of M){if(!A)return;q.push(A)}return[m,G,L,C,...q]},w=l?g(h):void 0,x=l&&v?g(v):void 0;if(l&&w&&(!t||x)){let P=this.installMaterialGpu(e,w,c,f?.maps,n?.uniform);if(t&&x&&u){let[m,G,L,C,...M]=x;P.skin={scene:m,reflection:G,motion:L,display:C,shadows:M,layout:u}}return P}let S=(P,m)=>this.compilePipelineAsync(P,m),R=Promise.all([Promise.all(this.materialPipelines(r,f,c,S)),t&&u?Promise.all(this.materialPipelines(r,f,u,S,t)):void 0]).then(([P,m])=>{if(this.disposed||I(i)?.version!==e.version||this.materialFeatures!==d)return;let G=this.installMaterialGpu(e,P,c,f?.maps,this.materialGpus.get(i)?.uniform);if(m&&u){let[L,C,M,q,...A]=m;G.skin={scene:L,reflection:C,motion:M,display:q,shadows:A,layout:u}}}).finally(()=>{this.pendingMaterials.delete(o)});return this.pendingMaterials.set(o,R),this.load(R,i),t&&!a?.skin?void 0:a}async prepareMaterials(){let e=this.deviceCache.surfaces.collect(this.nativeAssetIds);await Promise.all(e.map(async({id:t,asset:i})=>{if(t!==i.id)return;j(i.value)&&await this.loadTextures(),i.value.liquid&&!i.value.ocean&&await this.loadLiquidShade();let r=this.textures?.materialTextures(i.value),n=this.materialBatchLayout(r?.maps),a=await Promise.all(this.materialPipelines(i.value,r,n,(d,o)=>this.compilePipelineAsync(d,o)));!this.disposed&&I(i.id)?.version===i.version&&this.installMaterialGpu(i,a,n,r?.maps)}))}materialBatchLayout(e=[],t){if(!e.length&&!t)return;let i=[t?"skin":"",...e.map(n=>n.kind!=="buffer"&&n.slot?`${n.kind}+`:n.kind)].join("/"),r=this.texturedLayouts.get(i);return r||this.texturedLayouts.set(i,r=this.createBatchLayout(e,t)),r}materialPipelines(e,t,i,r,n){let a=n?[...N,n.skinVertexLayout]:N,d=this.environment?.gpu,o=(l,p=!1)=>{let h=!l&&(!!e.liquid||e.transmission>0),v=k(e,h,l,this.msaaCount>1,t,n,this.liquidShade,d?.shader,this.areaLight,!1,p,t?void 0:this.deviceCache.surfaces.get(e)?.pair);h&&e.ocean&&!this.oceanSurface&&(this.oceanSurface=ke(this.device,this.createLiquidBindings(!0)));let g=h&&(e.ocean?this.oceanSurface?.gpu.layout:this.liquidBindings),w=[e.alpha,e.shading,l,p,p?Y:this.sceneFormat,e.liquid,e.depthWrite,e.doubleSided,l?1:this.msaaCount,B(i??this.batchLayout),B(d?.layout??this.shadowLayout),g?B(g):0,v].join("/");return r(w,()=>{let x=i||g||d?this.pipelineLayout([this.sharedLayout,i??this.batchLayout,d?.layout??this.shadowLayout,...g?[g]:[]]):this.materialLayout,S=this.shaderModule(v);return{layout:x,vertex:{module:S,entryPoint:"vertexMain",buffers:a},fragment:{module:S,entryPoint:e.shading==="lit"?"litMain":"unlitMain",targets:[{format:p?Y:this.sceneFormat,blend:Qe(e.alpha)}]},primitive:{topology:"triangle-list",cullMode:e.doubleSided?"none":"back",frontFace:l?"cw":"ccw"},depthStencil:{format:"depth32float",depthWriteEnabled:e.depthWrite,depthCompare:"less"},multisample:{count:l?1:this.msaaCount}}})},f=(e.alpha==="opaque"||e.alpha==="mask")&&e.transmission===0,c=this.effects?.postPipelines.motion,u;if(c&&f&&e.depthWrite){let l=k(e,!1,!1,!1,t,n,"",void 0,void 0,!0);u=r(`motion/${e.doubleSided}/${this.msaaCount}/${B(i??this.batchLayout)}/${l}`,()=>c.material(l,this.sharedLayout,i??this.batchLayout,a,e.doubleSided,this.msaaCount))}return[o(!1),this.reflectionsEnabled&&f&&!e.liquid?o(!0):void 0,u,e.tonemapped?void 0:o(!1,!0),...e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||n)?this.materialShadows(e,t,i,r,a,n):[]]}materialShadows(e,t,i,r,n,a){let d=k(e,!1,!1,!1,t,a),o,f=i??this.batchLayout,c=i?this.pipelineLayout([this.sharedLayout,f]):this.deviceCache.dirShadowLayout,u=i?this.pipelineLayout([this.sharedLayout,f,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,l=B(f);return[0,1,2,3,4].map(p=>r(`shadow/${e.alpha}/${p}/${l}/${d}`,()=>D(o??=this.shaderModule(d),p===4?u:c,p,e.alpha==="mask",n)))}installMaterialGpu(e,[t,i,r,n,...a],d,o,f=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})){let c=e.value;this.writeMaterialUniform(f,c);let u={version:e.version,features:this.materialFeatures,uniform:f,scenePipeline:t,reflectionPipeline:i,motion:r,displayPipeline:n,shadowVariants:a,layout:d,maps:o,alpha:c.alpha,liquid:!!c.liquid||c.transmission>0,ocean:!!c.ocean,sort:c.sort};return this.materialGpus.set(e.id,u),u}writeMaterialUniform(e,t){let i=new Float32Array(28);i[0]=t.color[0],i[1]=t.color[1],i[2]=t.color[2],i[3]=t.color[3],i[4]=t.emissive[0],i[5]=t.emissive[1],i[6]=t.emissive[2],i[7]=t.alphaCutoff,i[8]=t.roughness,i[9]=t.metalness,i[10]=this.deviceCache.surfaces.get(t)?.index??0,i[11]=t.alpha==="multiply"?1:0,i[12]=t.normalScale??1,i[13]=t.gltf?.strength??1,i[14]=t.clearcoatRoughness,i[16]=t.transmission,i[17]=t.ior,i[18]=t.thickness,i[19]=t.clearcoat,i[20]=t.attenuationColor[0],i[21]=t.attenuationColor[1],i[22]=t.attenuationColor[2],i[23]=Number.isFinite(t.attenuationDistance)?t.attenuationDistance:0,i[24]=((t.ior-1)/(t.ior+1))**2*t.specular,i[25]=t.environmentIntensity,i[26]=t.specular,this.device.queue.writeBuffer(e,0,i)}ensureMeshGpu(e){if(!U(e))return;let i=he.resolve(e);if(!i)return;let r=i.value,n=this.meshBuffers.get(i.id),a=n?.version===i.record.version?n:void 0,d=r.skin&&Ge.animated?.has(this.world);if(a&&(!d||a.skin))return a;d&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(g=>{this.disposed||(this.skinGpu=g)}),this.load(this.loadingSkinGpu,b));let o=d&&r.skin?this.skinGpu?.skinBuffer(this.device,r.skin,r.vertices.length/9):void 0;if(a)return a.skin=o,X(i.id,i.record.gpu+(o?.size??0)),a;let f=this.device.createBuffer({size:Math.max(36,r.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(f,0,r.vertices);let c=this.device.createBuffer({size:Math.max(4,r.indices.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(c,0,r.indices);let u=Te(r),l=this.defaultAttrsBuffer,p=0;u&&(l=this.device.createBuffer({size:Math.max(_,u.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(l,0,u),p=u.byteLength);let h=r.vertices.byteLength+r.indices.byteLength+p+(o?.size??0),v={vertices:f,attrs:l,indices:c,count:r.indices.length,radius:r.radius,skin:o,version:i.record.version};return this.meshBuffers.set(i.id,v),X(i.id,h),v}requestAsset(e){let t=U(e)?.kind;return t==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.post&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):t!=="mesh"&&t!=="material"&&t!=="renderTarget"||this.nativeAssetIds.has(e)?!1:(this.nativeAssetIds.add(e),t==="renderTarget"&&(this.needsOutputs=!0,this.post&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadComputes(){return this.loadingComputes??=Promise.all([import("./computeGpu.js"),this.world.nativeWorld?.(6,2)]).then(([{ComputeGpu:e}])=>{this.disposed||(this.computes=new e(this.device))})}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount))})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:t})=>t(this.device,this.msaaCount,this.sceneFormat)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:t})=>t(this.device,this.msaaCount,k({}),this.sharedLayout,this.shadowLayout,this.sceneFormat))]).then(([,t])=>{this.disposed?t.uniform.destroy():this.depthOverlays[e]=t})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(async([{EffectGpu:e}])=>{if(this.disposed)return;let t=await e.create(this.device,this.post,this.outputFormat,this.msaaCount>1);this.disposed||(this.effects=t,await Promise.all([t.prepare(this.effectIds),t.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let t=this.effects;!t||this.disposed||(e==="depthOfField"?await t.loadDepthOfField():t.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:i})=>i(this.device,t)))})}requestNativeAssets(e){let t=!1;for(let i of e)if(i===0&&this.oceanSurface){let r=this.oceanSurface.gpu;this.load(new Promise(n=>queueMicrotask(n)).then(()=>Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)])).then(([{OceanWaves:n}])=>n.create(this.device,r)).then(n=>{this.disposed?n.dispose():this.ocean=n}),b)}else if(i===1||i===4){let r=i===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(r),b)}else if(i===2)this.load(this.loadEnvironment(),b);else if(i===3)this.load(this.loadAreaLights(),b);else if(i===5||i===6){let r=i===5?"depthOfField":"motionBlur";this.load(this.loadLens(r),b)}else if(i===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),b);else if(U(i)?.kind==="texture"){let r=this.environment?.gpu;if(r){for(let n of this.world.query(z))if(n.get(z).texture===i){r.textureIds.has(i)||(r.textureIds.add(i),this.textures||this.load(this.loadTextures(),i),t=!0);break}if(r.textureIds.has(i))continue}if(this.lutIds.has(i))continue;this.lutIds.add(i),this.textures||this.load(this.loadTextures(),i),t=!0}else this.requestAsset(i)&&(t=!0);return t}nativeAssets(){let e=we();e&&!this.loadingComputes&&this.load(this.loadComputes(),e),e&&!this.textures&&this.computes?.needsTextures()&&this.load(this.loadTextures(),e);let t=[];for(let c of this.nativeAssetIds){let u=U(c);if(u||this.nativeAssetIds.delete(c),u?.kind!=="mesh")continue;let l=this.ensureMeshGpu(c);l&&t.push({id:c,vertices:l.vertices,attrs:l.attrs,indices:l.indices,count:l.count,radius:l.radius,skin:l.skin})}let i=[],r=this.textures?.uploads,n=t.some(c=>c.skin)?this.skinGpu:void 0;for(let{id:c,asset:u}of this.deviceCache.surfaces.collect(this.nativeAssetIds)){let l=this.ensureMaterialGpu(u,n);if(!l)continue;let p=u.value,h=(l.alpha==="opaque"||l.alpha==="mask")&&!l.liquid,v=r&&l.maps?.map(w=>r.bind(w,x=>this.requestAsset(x)));if(v?.includes(void 0))continue;let g={id:c,opaque:h,liquid:l.liquid,ocean:l.ocean,depthWrite:p.depthWrite,shadows:h,displaced:!!p.vertex,defaultMaterial:c===b,sort:l.sort,scene:l.scenePipeline,reflection:l.reflectionPipeline,motion:l.motion,display:l.displayPipeline,shadowVariants:l.shadowVariants,skin:n&&l.skin,uniform:l.uniform,layout:l.layout,maps:v};i.push(g)}t.sort((c,u)=>c.id-u.id);let a=c=>c.opaque?0:c.liquid?1:2;i.sort((c,u)=>a(c)-a(u)||c.sort-u.sort||c.id-u.id);let d=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},o=[];if(r)for(let c of this.lutIds){let{view:u,sampler:l}=r.get({id:c,kind:"3d",srgb:!1});U(c)?.state==="ready"&&o.push({id:c,group:this.post.lutGroup(u,l)})}let f=this.effects?.assets(this.effectIds,r,c=>this.requestAsset(c),(c,u)=>this.load(c,u));return i.some(c=>c.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),b),{meshes:t,materials:i,skinned:!!n,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:d,luts:o,...this.depthOverlays,effects:f,computes:this.computes?.assets(r,(c,u)=>this.load(c,u)),effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(r),sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,t=this.outputFormat,i=e.displayLayers.get(t);if(!i){let r=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),n={srcFactor:"one",dstFactor:"one-minus-src-alpha"};i=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:r,entryPoint:"cover"},fragment:{module:r,entryPoint:"over",targets:[{format:t,blend:{color:n,alpha:n}}]}}).catch(a=>{throw e.displayLayers.delete(t),a}),e.displayLayers.set(t,i)}return i.then(r=>{this.disposed||(this.displayLayer=r)}).catch(r=>{throw this.loadingDisplayLayer=void 0,r})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:Z,maxBatches:this.maxBatches,frameStride:Q,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,sunShadow16:!0,hdr11:this.sceneFormat==="rg11b10ufloat",...this.nativeAssets()}}nativeTargets(e,t){return(!this.backing||this.size[0]!==e||this.size[1]!==t)&&(this.backing?.dispose(),this.size=[e,t],this.backing=this.post.createTargets(e,t,this.msaaCount)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}dispose(){this.disposed=!0,this.deviceCache.renderers.delete(this),this.unsubEvict(),this.unsubAsset(),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())e.vertices.destroy(),e.attrs!==this.defaultAttrsBuffer&&e.attrs.destroy(),e.indices.destroy(),e.skin?.destroy();for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{re as Renderer,W as SurfaceSlots,Je as asError};
