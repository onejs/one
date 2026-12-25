import z from"typegpu";import*as y from"typegpu/data";import{gpuDevice as de}from"../../platform/gpuDevice.js";import{markUploaded as Y,onAssetEvict as ue,recordOf as k,scheduleNotify as fe,touchAsset as Q}from"../assets.js";import{referencedAsset as pe}from"../world.js";import{AmbientOcclusion as he,AreaLight as me,Camera as F,ColorGrade as Z,DepthOfField as ve,meshStore as ye,MotionBlur as ge,OrthographicCamera as Pe,PerspectiveCamera as we,PlanarReflection as be,renderMaterial as I,standard as b,VolumetricFog as xe,meshLods as Ge}from"./components.js";import{Compute as Se,firstCompute as Le}from"./compute.js";import{Atmosphere as Ue,LightProbes as N,ReflectionProbe as ke,Skybox as T}from"./environment.js";import{fogWGSL as Be}from"./fog.js";import{sceneHooks as Re}from"./input.js";import{CLUSTER_COUNT as J,CLUSTER_X as A,CLUSTER_Y as $,CLUSTER_Z as Ce,clusterShader as Me}from"./lighting.js";import{lightingWGSL as _}from"./lightingWGSL.js";import{createOceanSurface as Te,spectralSurface as ze}from"./oceanSurface.js";import{PostStack as qe,resolveHdrFormat as Ee}from"./post.js";import{resolveQuality as Ae}from"./quality.js";import{attributeStride as K,LightInput as Ie,packVertexAttributes as Fe,Surface as j,SurfaceInput as oe,VertexInput as $e,VertexOutput as Oe}from"./surface.js";import{unrollLoops as De}from"./unrollLoops.js";import{billboardBit as Ve,entityIndexMask as We}from"./visibility.js";var Ne="rgba8unorm",ee=256,te=1024,_e=64,ie=268435456,je=536870912,Xe=196,O=[Se,N],He=(s,e,i,t,r,n=!1)=>`
${_.structs}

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

${t??""}
${r??""}

struct VertexIn {
  @location(0) position: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,
  ${i?.skinInputs??""}
  ${s.instances?.levels?"@location(9) slot: u32,":""}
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
  let e = entry & ${We}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${Ve}u) != 0u) {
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

${i?.skinShader??""}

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
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${ie}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${ie}u) != 0u || (layers & frame.casterMask) == 0u;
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
  ${t?`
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

${_.shadows}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vp = frame.view * vec4f(world, 1.0);
  let depth = max(-vp.z, frame.clusterParams.x);
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let zNorm = clamp(log(depth / near) / log(far / near), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${Ce}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${A})), ${A-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${$})), ${$-1}u);
  return cx + cy * ${A}u + cz * ${A*$}u;
}

${Be}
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
  let receivesShadow = (in.entityFlags & ${je}u) == 0u;

  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * (1.0 - metalness * 0.85) * hemiColor * (frame.ambient.w / PI) * surf.occlusion;
  ${t?.includes("fn bouncedLight(")?`let bounced = bouncedLight(in.world, sn);
  let outdoors = 1.0 - bounced.a;
  radiance = radiance * outdoors + albedo * (1.0 - metalness) * bounced.rgb * (surf.occlusion / PI);`:"let outdoors = 1.0;"}

  if (frame.displayParams.y + frame.displayParams.z > 0.0) {
    let r = roughness * vec4f(-1.0, -0.0275, -0.572, 0.022) + vec4f(1.0, 0.0425, 1.04, -0.04);
    let a = min(r.x * r.x, exp2(-9.28 * max(dot(sn, view), 0.0))) * r.x + r.y;
    let ab = vec2f(-1.04, 1.04) * a + r.zw;
    let spec = mix(vec3f(matUniform.response.x), albedo, metalness) * ab.x + ab.y * mix(matUniform.response.z, 1.0, metalness);
    let environment = surf.occlusion * matUniform.response.y;
    radiance += (albedo * (1.0 - metalness) * (1.0 - spec) * envLight(sn, 1.3, in.world) * frame.displayParams.y * outdoors + spec * envLight(reflect(-view, sn), min(1.3, roughness * roughness * 1.6), in.world) * frame.displayParams.z) * environment;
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
`,Ke=`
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
`,Ye=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,Qe=s=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${s?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,Ze=`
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
`,Je=`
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
`,D={volume:z.fn([y.vec4f,y.vec3f,y.vec3f,y.f32],y.vec4f)`(c, p, r, t) { return c; }`,liquid:z.fn([y.vec4f,y.vec3f,y.vec3f,y.vec3f,y.f32,y.f32],y.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:z.fn([y.vec3f,y.f32],y.vec3f)`(w, t) { return vec3f(0.0); }`},et=z.fn([oe],j)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:j}),re=new Map,tt=1,ae=new WeakMap;function R(s){let e=ae.get(s);return e===void 0&&(e=tt++,ae.set(s,e)),e}var X=class extends WeakMap{byCode=new Map;collect(e){let i=[],t=new Map;for(let r of e){if(k(r)?.kind!=="material")continue;let n=I(r);if(!n)continue;i.push({id:r,asset:n});let o=n.value;if(!o.surface||this.has(o)||o.shading!=="lit"||o.alpha!=="opaque"||o.doubleSided||!o.depthWrite||!o.tonemapped||o.clearcoat||o.volume||o.liquid||o.ocean||o.vertex||o.instances||o.particles||H(o))continue;let u=B(o),a=this.byCode.get(u);if(!a){let c=t.get(o.light);c?(c.second=o.surface,t.delete(o.light),a={pair:c,index:1}):(a={pair:{first:o.surface},index:0},t.set(o.light,a.pair)),this.byCode.set(u,a)}this.set(o,a)}return i}},se=new WeakMap;function le(){let s=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:s,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:s,sampler:{type:"comparison"}},{binding:2,visibility:s,texture:{sampleType:"depth"}},{binding:3,visibility:s|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function it(s){let e=se.get(s);if(e)return e;let i=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,t=s.createBindGroupLayout({entries:[{binding:0,visibility:i,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:Xe*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),r=s.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:i,buffer:{type:"uniform"}}]}),n=s.createBindGroupLayout({entries:le()}),o=s.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),u=s.createPipelineLayout({bindGroupLayouts:[t,r,n]}),a=s.createPipelineLayout({bindGroupLayouts:[t,r]}),c=s.createPipelineLayout({bindGroupLayouts:[t,r,o]}),p=s.createPipelineLayout({bindGroupLayouts:[t]}),l=s.createSampler({minFilter:"linear",magFilter:"linear"}),f=s.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),d=s.createBuffer({size:K*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),h={renderers:new Set,surfaces:new X,shaderModules:new Map,sharedLayout:t,batchLayout:r,shadowLayout:n,atlasTileReadLayout:o,materialLayout:u,dirShadowLayout:a,atlasShadowLayout:c,clearLayout:p,reflectionSampler:l,shadowSampler:f,defaultAttrsBuffer:d,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,coreMsaa:new Map,reflectionSky:new Map,displayLayers:new Map};return s.lost.then(v=>{if(v.reason!=="destroyed")for(let g of h.renderers)g.onError(new Error(`WebGPU device lost: ${v.message}`))}),se.set(s,h),h}function B(s,e=!1,i=!1,t=!0,r,n,o="",u,a,c=!1,p=!1,l){let f=!!s.ocean,d=!!s.liquid||(s.transmission??0)>0,h=s.particles&&r?r.maps.length-1:-1,v=h<0?void 0:`particle = data${h}[instance];${s.particles?.placement}`,g=l?.first??s.surface,P=`
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${s.alpha==="mask"};
const reflectionPass: bool = ${i};
const generatedBatch: bool = ${!!(s.instances||s.particles)};
const vertexHook: bool = ${!!s.vertex};
const volumeOutput: bool = ${!!s.volume};
${He(s,h<0?void 0:`Element${h}`,n,u,a,c)}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${n?"let local = skinVertex(in, instance);":""}
  ${(n&&v?v.replaceAll("in.position","local.position").replaceAll("in.normal","local.normal"):v)??(s.instances?`
  let m = instancePlacement(${s.instances.levels?"in.slot":"instance"});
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
  ${p?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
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
  ${l?.second?"if (matUniform.pbr.z == 1.0) { return secondSurface(input); }":""}
  return userSurface(input);
}
${e?Ke:""}
${e&&d?Qe(t):""}
${f&&e&&ze||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
${e&&d?f?Je:s.liquid?o:Ze:Ye}
`,G=[s.vertex,s.instances?.place,s.volume,s.liquid,s.ocean,g,l?.second,s.light,...r?.maps.flatMap(m=>m.kind==="buffer"?[m.data.data]:[m.slot?.texture,m.slot?.sampler])??[]],x=re.get(P)??[],S=x.find(({keys:m})=>m.every((L,U)=>L===G[U]));if(S)return S.code;let w=z.resolve({config:r?.config,externals:{...r?.externals,Surface:j,SurfaceInput:oe,LightInput:Ie,VertexInput:$e,VertexOutput:Oe,...s.vertex&&{userVertex:s.vertex},...s.instances&&{instancePlacement:s.instances.place},volumeScatter:s.volume??D.volume,liquidSurface:s.liquid??D.liquid,oceanShoal:s.ocean??D.ocean,userSurface:g??et,...l?.second&&{secondSurface:l.second},...s.light&&{userLight:s.light}},template:P});return x.push({keys:G,code:w}),re.set(P,x),w}function rt(s){switch(s){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var ce=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:K,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}],at={arrayStride:4,stepMode:"instance",attributes:[{shaderLocation:9,offset:0,format:"uint32"}]};function V(s,e,i,t=!1,r=ce){return{layout:e,vertex:{module:s,entryPoint:i===4?"atlasShadowMain":"shadowMain",buffers:r,constants:i===4?void 0:{shadowLayer:i}},fragment:t?{module:s,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:i===4?"depth32float":"depth16unorm",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function H(s){return s.colorTexture||s.ormTexture||s.normalTexture||s.emissiveTexture||s.gltf?.occlusion||s.textures?.length||s.buffers?.length||s.particles}var st=s=>s instanceof Error?s:new Error(String(s)),W=()=>import("./sceneLights.js").then(({sceneLights:s})=>s(_)),ne=class s{constructor(e,i,t,r,n){this.device=e;this.outputFormat=t;this.sceneFormat=r;this.world=n;this.quality=i,this.msaaCount=i.msaa;let o=O.findLastIndex(a=>n.count(a))+1;this.laterComponents=O.slice(0,o),this.unusedComponents=O.slice(o);let u=it(e);this.deviceCache=u,this.sharedLayout=u.sharedLayout,this.batchLayout=u.batchLayout,this.shadowLayout=u.shadowLayout,this.atlasTileReadLayout=u.atlasTileReadLayout,this.materialLayout=u.materialLayout,this.reflectionSampler=u.reflectionSampler,this.shadowSampler=u.shadowSampler,this.defaultAttrsBuffer=u.defaultAttrsBuffer,this.texturedLayouts=u.texturedLayouts,this.pipelines=u.pipelines,this.pendingPipelines=u.pendingPipelines,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:te*_e,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*ee,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:J*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:J*i.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubAsset=this.world.listen(pe,a=>{this.requestAsset(a)&&fe()}),this.unsubEvict=ue(a=>{if(a.kind==="renderTarget")this.outputs?.evict(a.id);else if(a.kind==="compute")this.computes?.evict(a.id);else if(a.kind==="buffer")import("./bufferGpu.js").then(({dropGpuBuffer:c})=>c(this.device,a.id));else if(a.kind==="effect")this.effects?.evict(a.id),this.effectIds.delete(a.id);else if(a.kind==="mesh"){let c=this.meshBuffers.get(a.id);c&&(c.vertices.destroy(),c.attrs!==this.defaultAttrsBuffer&&c.attrs.destroy(),c.indices.destroy(),c.skin?.destroy(),this.meshBuffers.delete(a.id))}else if(a.kind==="material"){let c=this.materialGpus.get(a.id);c&&(c.uniform.destroy(),this.materialGpus.delete(a.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,i){this.loads++,Promise.resolve(e).then(()=>{this.disposed||Q(i)},t=>{this.disposed||this.onError(st(t))}).finally(()=>this.loads--)}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;loadingPost;ocean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;effects;computes;cameraMaterials;instanceLevels;loadingLevels;lightProbes;occlusion;loadingLightProbes;loadingCameraMaterials;loadingComputes;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;effectIds=new Set;size=[0,0];msaaCount;nativeAssetIds=new Set([b]);lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;unsubAsset;quality;laterComponents;unusedComponents;static async requestDevice(){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let e=await de(navigator.gpu);if(!e)throw new Error("No WebGPU adapter is available");return e}static async create(e,i,t){let r=navigator.gpu.getPreferredCanvasFormat(),n=Ae(t),o=e.count(F)>0||e.count(we)>0||e.count(Pe)>0;if(o)for(let c of e.query(F)){let p=c.get(F);if(p.clear==="color"&&p.clearColor.w<1){o=!1;break}}let u=Ee(i,o),a=new s(i,n,r,u,e);a.deviceCache.renderers.add(a);try{e.forEachReferencedAsset(f=>a.requestAsset(f)),a.reflectionsEnabled=e.count(be)>0;for(let f of e.query(Z)){let{lut:d}=f.get(Z);d&&a.lutIds.add(d)}let c=Array.from(a.nativeAssetIds).some(f=>k(f)?.kind==="material"&&I(f)?.value.tonemapped===!1),p=Promise.all([(e.count(T)||e.count(Ue)||e.count(ke))&&a.loadEnvironment(),e.count(N)&&a.loadLightProbes(),e.count(me)&&a.loadAreaLights()]);a.loadingPost=qe.create(i,r,u).then(f=>{if(a.disposed)return f.dispose();a.post=f});let l=n.antialias==="taa"?a.loadTemporal():e.count(ge)&&a.loadLens("motionBlur");return await Promise.all([a.loadingPost,a.needsOutputs&&a.loadOutputs(),a.effectIds.size&&a.loadEffects(),e.count(ve)&&a.loadLens("depthOfField"),p.then(()=>a.prepareCorePipelines()),Promise.all([p,l]).then(()=>a.prepareMaterials()),c&&a.loadDisplayLayer(),a.lutIds.size&&a.loadTextures(),e.count(he)&&a.loadDepthOverlay("ao"),e.count(xe)&&a.loadDepthOverlay("volumetricFog")]),a}catch(c){throw a.dispose(),c}}shadowEntries(){return le()}pipelineLayout(e){let i=e.map(R).join(":"),t=this.deviceCache.pipelineLayouts.get(i);return t||(t=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(i,t)),t}createLiquidBindings(e){let i=`${e?1:0}:${this.msaaCount>1?1:0}`,t=this.deviceCache.liquidBindings.get(i);if(t)return t;let r=GPUShaderStage.FRAGMENT,n=GPUShaderStage.VERTEX|r,o=[{binding:0,visibility:r,texture:{sampleType:"float"}},{binding:1,visibility:r,sampler:{type:"filtering"}},{binding:2,visibility:r,texture:{sampleType:"float"}},{binding:3,visibility:r,texture:{sampleType:"depth",multisampled:this.msaaCount>1}}];return e&&o.push({binding:4,visibility:n,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:r,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:n,sampler:{type:"filtering"}}),t=this.device.createBindGroupLayout({entries:o}),this.deviceCache.liquidBindings.set(i,t),t}createBatchLayout(e,i){let t=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];return e.length&&t.push(...this.textures.materialLayoutEntries(e)),i&&t.push({binding:i.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:t})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:i,materialLayoutEntries:t}])=>{this.disposed||(this.textures={uploads:new e(this.device),materialTextures:i,materialLayoutEntries:t})})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}shaderModule(e){let i=this.deviceCache.shaderModules,t=i.get(e);return t||(t=this.device.createShaderModule({code:De(e)}),i.set(e,t)),t}compilePipelineAsync(e,i){let t=this.pipelines.get(e);if(t)return Promise.resolve(t);let r=this.pendingPipelines.get(e);return r||(r=this.device.createRenderPipelineAsync(i()).then(n=>(this.pipelines.set(e,n),this.pendingPipelines.delete(e),n)).catch(n=>{throw this.pendingPipelines.delete(e),n}),this.pendingPipelines.set(e,r)),r}createSkyPipeline(e,i,t){let r=t??this.shaderModule(B({},!1,e,!1,void 0,void 0,"",i?.shader));return this.device.createRenderPipelineAsync({layout:i?this.pipelineLayout([this.sharedLayout,i.emptyLayout,i.layout]):this.deviceCache.clearLayout,vertex:{module:r,entryPoint:"skyVertex"},fragment:{module:r,entryPoint:"skyFragment",targets:[{format:this.sceneFormat}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){let e=()=>{let t=this.deviceCache.reflectionSky.get(this.sceneFormat);return t||(t=this.createSkyPipeline(!0).catch(r=>{throw this.deviceCache.reflectionSky.delete(this.sceneFormat),r}),this.deviceCache.reflectionSky.set(this.sceneFormat,t)),t},{environment:i}=this;return this.loadingReflectionSky??=Promise.all([i?i.reflectionSky??this.createSkyPipeline(!0,i.gpu):e(),this.world.nativeWorld?.(6,4)]).then(([t])=>{this.disposed||(i?i.reflectionSky=t:this.reflectionSky=t)}).catch(t=>{throw this.loadingReflectionSky=void 0,t})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let i=await e.create(this.device,this.shadowEntries(),this.laterComponents.includes(N),this.sceneFormat);if(this.disposed){i.neutral.destroy();return}for(let n of this.world.query(T))i.textureIds.add(n.get(T).texture);let[t,r]=await Promise.all([this.createSkyPipeline(!1,i),this.reflectionsEnabled?this.createSkyPipeline(!0,i):void 0,i.textureIds.size&&this.loadTextures(),this.reflectionsEnabled&&this.world.nativeWorld?.(6,4)]);this.disposed?i.neutral.destroy():this.environment={gpu:i,sky:t,reflectionSky:r}})}loadLevels(){return this.loadingLevels??=Promise.all([import("./instanceLevels.js"),this.world.nativeWorld?.(6,2)]).then(([{InstanceLevels:e}])=>{this.instanceLevels=new e(this.device)})}loadLightProbes(){return this.loadingLightProbes??=Promise.all([import("./lightProbesGpu.js"),this.loadEnvironment(),this.world.nativeWorld?.(6,1),W()]).then(async([{LightProbesGpu:e,materialProbesWGSL:i},,,t])=>{let r=await e.create(this.device,t);this.disposed||!this.environment||(this.environment.gpu.shader+=i,this.lightProbes=r)})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3|+!!this.lightProbes<<4}async prepareCorePipelines(){let e=this.deviceCache,i=()=>this.shaderModule(B({}));if(!e.coreBase){let u=i(),a=c=>this.device.createRenderPipelineAsync(V(u,e.dirShadowLayout,c));e.coreBase=Promise.all([Promise.all([0,1,2,3].map(a)),this.device.createRenderPipelineAsync(V(u,e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:u,entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule(Me),entryPoint:"assign"}})]).then(([c,p,l,f])=>({shadows:c,atlasShadow:p,atlasClear:l,cluster:f})).catch(c=>{throw e.coreBase=void 0,c})}let t=`${this.msaaCount}:${this.sceneFormat}`,r=e.coreMsaa.get(t);if(!r){let u=i(),a=c=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:u,entryPoint:"depthClearVertex"},fragment:{module:u,entryPoint:"cameraClear",targets:[{format:this.sceneFormat,writeMask:c?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}});r=Promise.all([this.createSkyPipeline(!1,void 0,u),a(!1),a(!0)]).then(([c,p,l])=>({sky:c,clear:[p,l]})).catch(c=>{throw e.coreMsaa.delete(t),c}),e.coreMsaa.set(t,r)}let[n,o]=await Promise.all([e.coreBase,r,this.reflectionsEnabled&&this.loadReflectionSky()]);this.shadowPipelines=n.shadows,this.atlasShadowPipeline=n.atlasShadow,this.atlasClearPipeline=n.atlasClear,this.skyPipeline=this.environment?.sky??o.sky,this.clearPipelines=o.clear,this.clusterPipeline=n.cluster}ensureMaterialGpu(e,i){let{id:t,value:r}=e,n=this.materialGpus.get(t),o=n?.features===this.materialFeatures?n:void 0;if(o?.version===e.version&&(!i||o.skin))return o;if(r.liquid&&!r.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),t),i&&!o?.skin?void 0:o;if(H(r)&&!this.textures)return this.load(this.loadTextures(),t),i&&!o?.skin?void 0:o;let u=this.materialFeatures,a=`${t}:${e.version}:${u}:${!!i}`;if(this.pendingMaterials.has(a))return i&&!o?.skin?void 0:o;let c=this.textures?.materialTextures(r),p=this.materialBatchLayout(c?.maps),l=i?this.materialBatchLayout(c?.maps,i):void 0,f=!0,d=w=>{let m=this.pipelines.get(w);return m||(f=!1),m},h=this.materialPipelines(r,c,p,d),v=i?this.materialPipelines(r,c,l,d,i):void 0,g=w=>{let[m,L,U,C,...M]=w;if(!m)return;let q=[];for(let E of M){if(!E)return;q.push(E)}return[m,L,U,C,...q]},P=f?g(h):void 0,G=f&&v?g(v):void 0;if(f&&P&&(!i||G)){let w=this.installMaterialGpu(e,P,p,c?.maps,n?.uniform);if(i&&G&&l){let[m,L,U,C,...M]=G;w.skin={scene:m,reflection:L,motion:U,display:C,shadows:M,layout:l}}return w}let x=(w,m)=>this.compilePipelineAsync(w,m),S=Promise.all([Promise.all(this.materialPipelines(r,c,p,x)),i&&l?Promise.all(this.materialPipelines(r,c,l,x,i)):void 0]).then(([w,m])=>{if(this.disposed||I(t)?.version!==e.version||this.materialFeatures!==u)return;let L=this.installMaterialGpu(e,w,p,c?.maps,this.materialGpus.get(t)?.uniform);if(m&&l){let[U,C,M,q,...E]=m;L.skin={scene:U,reflection:C,motion:M,display:q,shadows:E,layout:l}}}).finally(()=>{this.pendingMaterials.delete(a)});return this.pendingMaterials.set(a,S),this.load(S,t),i&&!o?.skin?void 0:o}async prepareMaterials(){let e=this.deviceCache.surfaces.collect(this.nativeAssetIds);await Promise.all(e.map(async({id:i,asset:t})=>{if(i!==t.id)return;H(t.value)&&await this.loadTextures(),t.value.liquid&&!t.value.ocean&&await this.loadLiquidShade();let r=this.textures?.materialTextures(t.value),n=this.materialBatchLayout(r?.maps),o=await Promise.all(this.materialPipelines(t.value,r,n,(u,a)=>this.compilePipelineAsync(u,a)));!this.disposed&&I(t.id)?.version===t.version&&this.installMaterialGpu(t,o,n,r?.maps)}))}materialBatchLayout(e=[],i){if(!e.length&&!i)return;let t=[i?"skin":"",...e.map(n=>n.kind!=="buffer"&&n.slot?`${n.kind}+`:n.kind)].join("/"),r=this.texturedLayouts.get(t);return r||this.texturedLayouts.set(t,r=this.createBatchLayout(e,i)),r}materialPipelines(e,i,t,r,n){let o=[...ce,...n?[n.skinVertexLayout]:[],...e.instances?.levels?[at]:[]],u=this.environment?.gpu,a=e.cameraMaterial,c=(d,h=!1)=>{let v=!d&&(!!e.liquid||e.transmission>0),g=B(e,v,d,this.msaaCount>1,i,n,this.liquidShade,u?.shader,this.areaLight,!1,h,i?void 0:this.deviceCache.surfaces.get(e)?.pair);v&&e.ocean&&!this.oceanSurface&&(this.oceanSurface=Te(this.device,this.createLiquidBindings(!0)));let P=v&&(e.ocean?this.oceanSurface?.gpu.layout:this.liquidBindings),G=a?.format??(h?Ne:this.sceneFormat),x=d||a?.format?1:this.msaaCount,S=[e.alpha,e.shading,d,h,G,e.liquid,e.depthWrite,e.doubleSided,x,R(t??this.batchLayout),R(u?.layout??this.shadowLayout),P?R(P):0,g].join("/");return r(S,()=>{let w=t||P||u?this.pipelineLayout([this.sharedLayout,t??this.batchLayout,u?.layout??this.shadowLayout,...P?[P]:[]]):this.materialLayout,m=this.shaderModule(a?.code?.(g)??g);return{layout:w,vertex:{module:m,entryPoint:"vertexMain",buffers:o},fragment:{module:m,entryPoint:e.shading==="lit"?"litMain":"unlitMain",targets:[{format:G,blend:a?.format?void 0:rt(e.alpha)}]},primitive:{topology:"triangle-list",cullMode:e.doubleSided?"none":"back",frontFace:d?"cw":"ccw"},depthStencil:{format:"depth32float",depthWriteEnabled:e.depthWrite,depthCompare:"less"},multisample:{count:x}}})},p=(e.alpha==="opaque"||e.alpha==="mask")&&e.transmission===0,l=this.effects?.postPipelines.motion,f;if(l&&p&&e.depthWrite&&!a){let d=B(e,!1,!1,!1,i,n,"",void 0,void 0,!0);f=r(`motion/${e.doubleSided}/${this.msaaCount}/${R(t??this.batchLayout)}/${d}`,()=>l.material(d,this.sharedLayout,t??this.batchLayout,o,e.doubleSided,this.msaaCount))}return[c(!1),this.reflectionsEnabled&&p&&!e.liquid?c(!0):void 0,f,e.tonemapped||a?void 0:c(!1,!0),...!a&&(e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||n))?this.materialShadows(e,i,t,r,o,n):[]]}materialShadows(e,i,t,r,n,o){let u=B(e,!1,!1,!1,i,o),a,c=t??this.batchLayout,p=t?this.pipelineLayout([this.sharedLayout,c]):this.deviceCache.dirShadowLayout,l=t?this.pipelineLayout([this.sharedLayout,c,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,f=R(c);return[0,1,2,3,4].map(d=>r(`shadow/${e.alpha}/${d}/${f}/${u}`,()=>V(a??=this.shaderModule(u),d===4?l:p,d,e.alpha==="mask",n)))}installMaterialGpu(e,[i,t,r,n,...o],u,a,c=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})){let p=e.value;this.writeMaterialUniform(c,p);let l={version:e.version,features:this.materialFeatures,uniform:c,scenePipeline:i,reflectionPipeline:t,motion:r,displayPipeline:n,shadowVariants:o,layout:u,maps:a,alpha:p.alpha,liquid:!!p.liquid||p.transmission>0,ocean:!!p.ocean,sort:p.sort};return this.materialGpus.set(e.id,l),l}writeMaterialUniform(e,i){let t=new Float32Array(28);t[0]=i.color[0],t[1]=i.color[1],t[2]=i.color[2],t[3]=i.color[3],t[4]=i.emissive[0],t[5]=i.emissive[1],t[6]=i.emissive[2],t[7]=i.alphaCutoff,t[8]=i.roughness,t[9]=i.metalness,t[10]=this.deviceCache.surfaces.get(i)?.index??0,t[11]=i.alpha==="multiply"?1:0,t[12]=i.normalScale??1,t[13]=i.gltf?.strength??1,t[14]=i.clearcoatRoughness,t[16]=i.transmission,t[17]=i.ior,t[18]=i.thickness,t[19]=i.clearcoat,t[20]=i.attenuationColor[0],t[21]=i.attenuationColor[1],t[22]=i.attenuationColor[2],t[23]=Number.isFinite(i.attenuationDistance)?i.attenuationDistance:0,t[24]=((i.ior-1)/(i.ior+1))**2*i.specular,t[25]=i.environmentIntensity,t[26]=i.specular,this.device.queue.writeBuffer(e,0,t)}ensureMeshGpu(e){if(!k(e))return;let t=ye.resolve(e);if(!t)return;let r=t.value,n=this.meshBuffers.get(t.id),o=n?.version===t.record.version?n:void 0,u=r.skin&&Re.animated?.has(this.world);if(o&&(!u||o.skin))return o;u&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(g=>{this.disposed||(this.skinGpu=g)}),this.load(this.loadingSkinGpu,b));let a=u&&r.skin?this.skinGpu?.skinBuffer(this.device,r.skin,r.vertices.length/9):void 0;if(o)return o.skin=a,Y(t.id,t.record.gpu+(a?.size??0)),o;let c=this.device.createBuffer({size:Math.max(36,r.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(c,0,r.vertices);let p=this.device.createBuffer({size:Math.max(4,r.indices.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(p,0,r.indices);let l=Fe(r),f=this.defaultAttrsBuffer,d=0;l&&(f=this.device.createBuffer({size:Math.max(K,l.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(f,0,l),d=l.byteLength);let h=r.vertices.byteLength+r.indices.byteLength+d+(a?.size??0),v={vertices:c,attrs:f,indices:p,count:r.indices.length,radius:r.radius,skin:a,version:t.record.version};return this.meshBuffers.set(t.id,v),Y(t.id,h),v}requestAsset(e){let i=k(e)?.kind;return i==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.post&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):i!=="mesh"&&i!=="material"&&i!=="renderTarget"||this.nativeAssetIds.has(e)?!1:(this.nativeAssetIds.add(e),i==="renderTarget"&&(this.needsOutputs=!0,this.post&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadComputes(){return this.loadingComputes??=Promise.all([import("./computeGpu.js"),W(),this.world.nativeWorld?.(6,2)]).then(([{ComputeGpu:e},i])=>{this.disposed||(this.computes=new e(this.device,this.msaaCount>1,this.world,i))})}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount,this.world))})}loadCameraMaterials(){return this.loadingCameraMaterials??=Promise.all([import("./cameraMaterial.js"),this.world.nativeWorld?.(6,1)]).then(([{CameraMaterials:e}])=>{this.cameraMaterials=new e})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:i})=>i(this.device,this.msaaCount,this.sceneFormat)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:i})=>i(this.device,this.msaaCount,B({}),this.sharedLayout,this.shadowLayout,this.sceneFormat))]).then(([,i])=>{this.disposed?i.uniform.destroy():this.depthOverlays[e]=i})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),W(),this.world.nativeWorld?.(6,1),this.loadingPost]).then(async([{EffectGpu:e},i])=>{if(this.disposed)return;let t=await e.create(this.device,this.post,this.outputFormat,this.msaaCount>1,i);this.disposed||(this.effects=t,await Promise.all([t.prepare(this.effectIds),t.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let i=this.effects;!i||this.disposed||(e==="depthOfField"?await i.loadDepthOfField():i.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:t})=>t(this.device,i,this.quality.antialias==="taa")))})}async loadTemporal(){let[{temporalGpu:e}]=await Promise.all([import("./temporalGpu.js"),this.loadLens("motionBlur")]),i=this.effects,t=i?.postPipelines.motion;t&&(i.postPipelines.temporal=await e(this.device,i,t.input,this.outputFormat))}requestNativeAssets(e){let i=!1;for(let t of e)if(t===0&&this.oceanSurface){let r=this.oceanSurface.gpu;this.load(new Promise(n=>queueMicrotask(n)).then(()=>Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)])).then(([{OceanWaves:n}])=>n.create(this.device,r)).then(n=>{this.disposed?n.dispose():this.ocean=n}),b)}else if(t===1||t===4){let r=t===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(r),b)}else if(t===2)this.load(this.loadEnvironment(),b);else if(t===3)this.load(this.loadAreaLights(),b);else if(t===5||t===6){let r=t===5?"depthOfField":"motionBlur";this.load(this.loadLens(r),b)}else if(t===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),b);else if(t===8)this.load(this.loadCameraMaterials(),b);else if(t===9)this.load(this.loadLightProbes(),b);else if(t===10&&!this.occlusion)this.load(Promise.all([import("./occlusionGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{occlusionGpu:r}])=>r(this.device,this.msaaCount>1)).then(r=>{this.occlusion=r}),b);else if(k(t)?.kind==="texture"){let r=this.environment?.gpu;if(r){for(let n of this.world.query(T))if(n.get(T).texture===t){r.textureIds.has(t)||(r.textureIds.add(t),this.textures||this.load(this.loadTextures(),t),i=!0);break}if(r.textureIds.has(t))continue}if(this.lutIds.has(t))continue;this.lutIds.add(t),this.textures||this.load(this.loadTextures(),t),i=!0}else this.requestAsset(t)&&(i=!0);return i}nativeAssets(){let e=Le();e&&!this.loadingComputes&&this.load(this.loadComputes(),e),e&&!this.textures&&this.computes?.needsTextures()&&this.load(this.loadTextures(),e);let i=[];for(let l of this.nativeAssetIds){let f=k(l);if(f||this.nativeAssetIds.delete(l),f?.kind!=="mesh")continue;let d=this.ensureMeshGpu(l);d&&i.push({id:l,vertices:d.vertices,attrs:d.attrs,indices:d.indices,count:d.count,radius:d.radius,lods:Ge(l),skin:d.skin})}let t=[],r=[...this.cameraMaterials?.assets(this.world,this.nativeAssetIds)??[],...this.lightProbes?.materials(this.nativeAssetIds)??[]],n=this.textures?.uploads,o=i.some(l=>l.skin)?this.skinGpu:void 0;for(let{id:l,asset:f}of this.deviceCache.surfaces.collect(this.nativeAssetIds)){let d=this.ensureMaterialGpu(f,o);if(!d)continue;let h=f.value,v=(d.alpha==="opaque"||d.alpha==="mask")&&!d.liquid,g=n&&d.maps?.map(x=>n.bind(x,S=>this.requestAsset(S)));if(g?.includes(void 0))continue;let P;if(h.instances?.levels&&!h.cameraMaterial&&(P=this.instanceLevels?.get(h.instances.place,this.textures?.materialTextures(h),x=>this.load(x,l)),!P)){!this.instanceLevels&&!this.loadingLevels&&this.load(this.loadLevels(),l);continue}let G={id:l,opaque:v,liquid:d.liquid,ocean:d.ocean,depthWrite:h.depthWrite,shadows:v&&!h.cameraMaterial,displaced:!!h.vertex,defaultMaterial:l===b,sort:d.sort,scene:d.scenePipeline,reflection:d.reflectionPipeline,motion:d.motion,display:d.displayPipeline,shadowVariants:d.shadowVariants,skin:o&&d.skin,uniform:d.uniform,layout:d.layout,maps:g,levels:P};t.push(G)}i.sort((l,f)=>l.id-f.id);let u=l=>l.opaque?0:l.liquid?1:2;t.sort((l,f)=>u(l)-u(f)||l.sort-f.sort||l.id-f.id);let a=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},c=[];if(n)for(let l of this.lutIds){let{view:f,sampler:d}=n.get({id:l,kind:"3d",srgb:!1});k(l)?.state==="ready"&&c.push({id:l,group:this.post.lutGroup(f,d)})}let p=this.effects?.assets(this.effectIds,n,l=>this.requestAsset(l),(l,f)=>this.load(l,f));return t.some(l=>l.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),b),{meshes:i,materials:t,skinned:!!o,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:a,luts:c,...this.depthOverlays,effects:p,computes:this.computes?.assets(n,l=>this.outputs?.view(l),(l,f)=>this.load(l,f)),cameraMaterials:r.length?r:void 0,effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,occlusion:this.occlusion,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(n),lightProbes:this.lightProbes?.pipelines,sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,i=this.quality.antialias==="taa"?this.sceneFormat:this.outputFormat,t=e.displayLayers.get(i);if(!t){let r=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),n={srcFactor:"one",dstFactor:"one-minus-src-alpha"};t=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:r,entryPoint:"cover"},fragment:{module:r,entryPoint:"over",targets:[{format:i,blend:{color:n,alpha:n}}]}}).catch(o=>{throw e.displayLayers.delete(i),o}),e.displayLayers.set(i,t)}return Promise.all([t,this.world.nativeWorld?.(6,4)]).then(([r])=>{this.disposed||(this.displayLayer=r)}).catch(r=>{throw this.loadingDisplayLayer=void 0,r})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:ee,maxBatches:this.maxBatches,frameStride:te,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,sunShadow16:!0,hdr11:this.sceneFormat==="rg11b10ufloat",...this.nativeAssets()}}nativeTargets(e,i){return(!this.backing||this.size[0]!==e||this.size[1]!==i)&&(this.backing?.dispose(),this.size=[e,i],this.backing=this.post.createTargets(e,i,this.msaaCount),this.computes&&this.outputs&&Q(b)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}dispose(){this.disposed=!0,this.deviceCache.renderers.delete(this),this.unsubEvict(),this.unsubAsset(),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())e.vertices.destroy(),e.attrs!==this.defaultAttrsBuffer&&e.attrs.destroy(),e.indices.destroy(),e.skin?.destroy();for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{ne as Renderer,X as SurfaceSlots,st as asError};
