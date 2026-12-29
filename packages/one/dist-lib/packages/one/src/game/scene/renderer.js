import T from"typegpu";import*as g from"typegpu/data";import{gpuDevice as he}from"../../platform/gpuDevice.js";import{markUploaded as Y,onAssetEvict as me,recordOf as R,release as ve,touchAsset as Q}from"../assets.js";import{watchAssetReferences as ye}from"../world.js";import{AmbientOcclusion as ge,AreaLight as Pe,Camera as F,ColorGrade as Z,DepthOfField as we,meshStore as be,MotionBlur as xe,OrthographicCamera as Se,PerspectiveCamera as Ge,PlanarReflection as Le,renderMaterial as ce,standard as x,VolumetricFog as Ue,meshLods as ke}from"./components.js";import{Compute as Be}from"./compute.js";import{Atmosphere as Re,LightProbes as N,ReflectionProbe as Ce,Skybox as z}from"./environment.js";import{fogWGSL as Me}from"./fog.js";import{sceneHooks as Te}from"./input.js";import{CLUSTER_COUNT as J,CLUSTER_X as A,CLUSTER_Y as $,CLUSTER_Z as ze,clusterShader as Ie}from"./lighting.js";import{lightingWGSL as H}from"./lightingWGSL.js";import{createOceanSurface as qe,spectralSurface as Ae}from"./oceanSurface.js";import{maxHdr as Ee,PostStack as Fe,resolveHdrFormat as $e}from"./post.js";import{resolveQuality as Oe}from"./quality.js";import{attributeStride as K,LightInput as De,packVertexAttributes as Ve,Surface as _,SurfaceInput as de,VertexInput as We,VertexOutput as Ne}from"./surface.js";import{unrollLoops as _e}from"./unrollLoops.js";import{billboardBit as je,entityIndexMask as Xe}from"./visibility.js";var He="rgba8unorm",ee=256,te=1024,Ke=64,ie=268435456,Ye=536870912,Qe=196,O=[Be,N],Ze=(r,e,i,t=!1)=>`
${H.structs}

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

struct VertexIn {
  @location(0) position: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,
  ${i?.skinInputs??""}
  ${r.instances?.levels?"@location(9) slot: u32,":""}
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
  let e = entry & ${Xe}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${je}u) != 0u) {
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

${t?"fn geometryVertex(in: VertexIn, instance: u32)":"@vertex fn vertexMain(in: VertexIn, @builtin(instance_index) instance: u32)"} -> VertexOut {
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
`,Je=(r,e,i)=>`
${e??""}
${i??""}
fn shadeLight(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, color: vec3f, shadow: f32, roughness: f32, metalness: f32, world: vec3f) -> vec3f {
  return ${r.light?"userLight(LightInput(albedo, n, v, l, color, shadow, roughness, metalness, world))":"evalBrdf(albedo, n, v, l, roughness, metalness, color * shadow)"};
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
  ${e?`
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
  ${e?`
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
  return vec3f(spec) * radiance * ndl;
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

${H.shadows}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vp = frame.view * vec4f(world, 1.0);
  let depth = max(-vp.z, frame.clusterParams.x);
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let zNorm = clamp(log(depth / near) / log(far / near), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${ze}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${A})), ${A-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${$})), ${$-1}u);
  return cx + cy * ${A}u + cz * ${A*$}u;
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
  let coat = ${r.clearcoat?"matUniform.layers.w":"0.0"};
  let coatRoughness = filteredRoughness(clamp(matUniform.mapParams.z, 0.04, 1.0), normalKernel);
  var coated = vec3f(0.0);
  let metalness = clamp(surf.metalness, 0.0, 1.0);
  let receivesShadow = (in.entityFlags & ${Ye}u) == 0u;

  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * (1.0 - metalness * 0.85) * hemiColor * (frame.ambient.w / PI) * surf.occlusion;
  ${e?.includes("fn bouncedLight(")?`let bounced = bouncedLight(in.world, sn);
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
    ${r.light?"if (dl.dirIlluminance.w <= 0.0) { continue; }":"if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }"}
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
      ${r.light?"if (light.colorIntensity.w <= 0.0) { continue; }":"if (light.colorIntensity.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }"}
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
`,et=`
${Me}
fn mist(world: vec3f) -> f32 {
  let eye = eyePosition();
  return fogAmount(world - eye, eye, frame.fogColorNear.w, frame.fogParams, frame.camera.w);
}

fn finish(rgb: vec3f, world: vec3f) -> vec3f {
  let fogRadiance = frame.fogColorNear.rgb * frame.displayParams.x;
  return mix(rgb, fogRadiance, mist(world));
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
`,tt=r=>`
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
  return ${r?"environmentSky(ray, col, 0.0)":"col"} * skyScale;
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
`,it=`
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
`,rt=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,at=r=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${r?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,st=`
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
`,nt=`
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
`,D={volume:T.fn([g.vec4f,g.vec3f,g.vec3f,g.f32],g.vec4f)`(c, p, r, t) { return c; }`,liquid:T.fn([g.vec4f,g.vec3f,g.vec3f,g.vec3f,g.f32,g.f32],g.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:T.fn([g.vec3f,g.f32],g.vec3f)`(w, t) { return vec3f(0.0); }`},ue=T.fn([de],_)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:_}),re=new Map,ot=1,ae=new WeakMap;function C(r){let e=ae.get(r);return e===void 0&&(e=ot++,ae.set(r,e)),e}var se=new WeakMap;function ne(r){if(!r)return"";let e=se.get(r);return e===void 0&&(e=T.resolve([r],{names:"random"}),se.set(r,e)),e}var j=class extends WeakMap{byCode=new Map;collect(e){let i=[],t=new Map;for(let a of e){if(R(a)?.kind!=="material")continue;let l=ce(a);if(!l)continue;i.push({id:a,asset:l});let n=l.value;if(this.has(n)||n.shading!=="lit"||n.alpha!=="opaque"||n.doubleSided||!n.depthWrite||!n.tonemapped||n.clearcoat||n.cameraMaterial||n.volume||n.liquid||n.ocean||n.vertex||n.instances||n.particles||X(n))continue;let u=`${ne(n.light)}\0${ne(n.surface)}`,s=this.byCode.get(u);if(!s){let d=t.get(n.light),f=n.surface??ue;d?(d.second=f,t.delete(n.light),s={pair:d,index:1}):(s={pair:{first:f},index:0},t.set(n.light,s.pair)),this.byCode.set(u,s)}this.set(n,s)}return i}},oe=new WeakMap;function fe(){let r=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:r,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:r,sampler:{type:"comparison"}},{binding:2,visibility:r,texture:{sampleType:"depth"}},{binding:3,visibility:r|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function lt(r){let e=oe.get(r);if(e)return e;let i=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,t=r.createBindGroupLayout({entries:[{binding:0,visibility:i,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:Qe*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),a=r.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:i,buffer:{type:"uniform"}}]}),l=r.createBindGroupLayout({entries:fe()}),n=r.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),u=r.createPipelineLayout({bindGroupLayouts:[t,a,l]}),s=r.createPipelineLayout({bindGroupLayouts:[t,a]}),d=r.createPipelineLayout({bindGroupLayouts:[t,a,n]}),f=r.createPipelineLayout({bindGroupLayouts:[t]}),h=r.createSampler({minFilter:"linear",magFilter:"linear"}),o=r.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),c=r.createBuffer({size:K*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),p={renderers:new Set,surfaces:new j,shaderModules:new Map,sharedLayout:t,batchLayout:a,shadowLayout:l,atlasTileReadLayout:n,materialLayout:u,dirShadowLayout:s,atlasShadowLayout:d,clearLayout:f,reflectionSampler:h,shadowSampler:o,defaultAttrsBuffer:c,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,coreMsaa:new Map,reflectionSky:new Map,displayLayers:new Map};return r.lost.then(m=>{if(m.reason!=="destroyed")for(let P of p.renderers)P.onError(new Error(`WebGPU device lost: ${m.message}`))}),oe.set(r,p),p}function M(r,{pass:e,reflectionBound:i=!1,reflect:t=!1,multisampled:a=!0,maps:l,skin:n,liquidShade:u="",environment:s,areaLight:d,display:f=!1,pair:h}={}){if(e){let{vertex:b,particles:U,instances:k}=r;r={vertex:b,particles:U,instances:k}}let o=!!r.ocean,c=!!r.liquid||(r.transmission??0)>0,p=r.particles&&l?l.maps.length-1:-1,m=p<0?void 0:`particle = data${p}[instance];${r.particles?.placement}`,P=h?.first??r.surface,w=`
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${r.alpha==="mask"};
const reflectionPass: bool = ${t};
const generatedBatch: bool = ${!!(r.instances||r.particles)};
const vertexHook: bool = ${!!r.vertex};
const volumeOutput: bool = ${!!r.volume};
${Ze(r,p<0?void 0:`Element${p}`,n,e==="motion")}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${n?"let local = skinVertex(in, instance);":""}
  ${(n&&m?m.replaceAll("in.position","local.position").replaceAll("in.normal","local.normal"):m)??(r.instances?`
  let m = instancePlacement(${r.instances.levels?"in.slot":"instance"});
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
${l?.declarations??""}
fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${r.vertex?"userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))":"VertexOutput(placed.world, placed.normal, in.custom)"};
}
fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${r.vertex?"materialVertex(in, placed, instanceCustom(placed.entity)).world":"placed.world"};
}
@fragment fn shadowMask(in: ShadowVertex) {
  if (${l?.alpha??"in.alpha"} < matUniform.emissive.w) { discard; }
}
${o&&i&&Ae||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
`,S=r.shading!=="unlit"||r.cameraMaterial||c,G=e?w:`
${w}
${S?Je(r,s,d):""}
${et}
${!r.shading||o?tt(s):""}
${l?.normalFunction??""}
fn blendColor(color: vec4f) -> vec4f {
  ${f?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`:`let rgb = clamp(color.rgb, vec3f(0.0), vec3f(${Ee}.0));`}
  return ${r.alpha==="premultiplied"?"vec4f(rgb * color.a, color.a)":"vec4f(rgb, color.a)"};
}
fn evalSurface(in: VertexOut, n: vec3f, view: vec3f, screen: vec2f) -> Surface {
  ${l?.orm??"let orm = vec3f(1.0);"}
  let input = SurfaceInput(
    ${l?.color??"in.color"}, in.world, in.local, ${l?.normal??"n"}, view, in.uv, in.custom,
    frame.camera.w, matUniform.pbr.x * orm.g, matUniform.pbr.y * orm.b,
    screen, in.instanceCustom, ${l?.emission??"matUniform.emissive.rgb"}, ${l?.occlusion??"1.0"}
  );
  ${h?.second?"if (matUniform.pbr.z == 1.0) { return secondSurface(input); }":""}
  return userSurface(input);
}
${i?it:""}
${i&&c?at(a):""}
${i&&c?o?nt:r.liquid?u:st:rt}
`,L=[r.vertex,r.instances?.place,r.volume,r.liquid,r.ocean,P,h?.second,r.light,...l?.maps.flatMap(b=>b.kind==="buffer"?[b.data.data]:[b.slot?.texture,b.slot?.sampler])??[]],v=re.get(G)??[],y=v.find(({keys:b})=>b.every((U,k)=>U===L[k]));if(y)return y.code;let B=T.resolve({names:"random",config:l?.config,externals:{...l?.externals,Surface:_,SurfaceInput:de,LightInput:De,VertexInput:We,VertexOutput:Ne,...r.vertex&&{userVertex:r.vertex},...r.instances&&{instancePlacement:r.instances.place},volumeScatter:r.volume??D.volume,liquidSurface:r.liquid??D.liquid,oceanShoal:r.ocean??D.ocean,userSurface:P??ue,...h?.second&&{secondSurface:h.second},...r.light&&{userLight:r.light}},template:G});return v.push({keys:L,code:B}),re.set(G,v),B}function ct(r){switch(r){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var pe=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:K,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}],dt={arrayStride:4,stepMode:"instance",attributes:[{shaderLocation:9,offset:0,format:"uint32"}]};function V(r,e,i,t=!1,a=pe){return{layout:e,vertex:{module:r,entryPoint:i===4?"atlasShadowMain":"shadowMain",buffers:a,constants:i===4?void 0:{shadowLayer:i}},fragment:t?{module:r,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:i===4?"depth32float":"depth16unorm",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function E(r,e){if(r)for(let[i,t]of r)e?.has(t)||(r.delete(i),ve(t))}function X(r){return r.colorTexture||r.ormTexture||r.normalTexture||r.emissiveTexture||r.gltf?.occlusion||r.textures?.length||r.buffers?.length||r.particles}var ut=r=>r instanceof Error?r:new Error(String(r)),W=()=>import("./sceneLights.js").then(({sceneLights:r})=>r(H)),le=class r{constructor(e,i,t,a,l){this.device=e;this.outputFormat=t;this.sceneFormat=a;this.world=l;this.quality=i,this.msaaCount=i.msaa;let n=O.findLastIndex(s=>l.count(s))+1;this.laterComponents=O.slice(0,n),this.unusedComponents=O.slice(n);let u=lt(e);this.deviceCache=u,this.sharedLayout=u.sharedLayout,this.batchLayout=u.batchLayout,this.shadowLayout=u.shadowLayout,this.atlasTileReadLayout=u.atlasTileReadLayout,this.materialLayout=u.materialLayout,this.reflectionSampler=u.reflectionSampler,this.shadowSampler=u.shadowSampler,this.defaultAttrsBuffer=u.defaultAttrsBuffer,this.texturedLayouts=u.texturedLayouts,this.pipelines=u.pipelines,this.pendingPipelines=u.pendingPipelines,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:te*Ke,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*ee,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:J*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:J*i.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubAsset=ye(l,s=>{this.requestAsset(s)&&(this.assetsChanged=!0,l.requestRender())}),this.unsubEvict=me(s=>{if(this.nativeAssetIds.delete(s.id),s.kind==="texture")this.lutIds.delete(s.id),this.environment?.gpu.textureIds.delete(s.id);else if(s.kind==="renderTarget")this.outputs?.evict(s.id);else if(s.kind==="compute")this.computes?.evict(s.id),this.computeIds.delete(s.id);else if(s.kind==="buffer")this.countBufferIds.delete(s.id);else if(s.kind==="effect")this.effects?.evict(s.id),this.effectIds.delete(s.id);else if(s.kind==="mesh"){let d=this.meshBuffers.get(s.id);d&&(d.vertices.destroy(),d.attrs!==this.defaultAttrsBuffer&&d.attrs.destroy(),d.indices.destroy(),d.skin?.destroy(),this.meshBuffers.delete(s.id))}else if(s.kind==="material"){let d=this.materialGpus.get(s.id);d&&(d.uniform.destroy(),this.materialGpus.delete(s.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,i){this.loads++,Promise.resolve(e).then(()=>{this.disposed||Q(i)},t=>{this.disposed||this.onError(ut(t))}).finally(()=>this.loads--)}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;loadingPost;ocean;loadingOcean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;effects;computes;cameraMaterials;instanceLevels;loadingLevels;lightProbes;occlusion;loadingLightProbes;loadingCameraMaterials;loadingComputes;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;effectIds=new Set;computeIds=new Set;countBufferIds=new Set;size=[0,0];msaaCount;nativeAssetIds=new Set([x]);assetsChanged=!1;lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;unsubAsset;quality;laterComponents;unusedComponents;static async requestDevice(){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let e=await he(navigator.gpu);if(!e)throw new Error("No WebGPU adapter is available");return e}static async create(e,i,t){let a=navigator.gpu.getPreferredCanvasFormat(),l=Oe(t),n=e.count(F)>0||e.count(Ge)>0||e.count(Se)>0;if(n)for(let d of e.query(F)){let f=d.get(F);if(f.clear==="color"&&f.clearColor.w<1){n=!1;break}}let u=$e(i,n),s=new r(i,l,a,u,e);s.deviceCache.renderers.add(s);try{e.forEachReferencedAsset(o=>s.requestAsset(o)),s.reflectionsEnabled=e.count(Le)>0;for(let o of e.query(Z)){let{lut:c}=o.get(Z);c&&s.lutIds.add(c)}let d=Array.from(s.nativeAssetIds).some(o=>R(o)?.kind==="material"&&ce(o)?.value.tonemapped===!1),f=Promise.all([(e.count(z)||e.count(Re)||e.count(Ce))&&s.loadEnvironment(),e.count(N)&&s.loadLightProbes(),e.count(Pe)&&s.loadAreaLights()]);s.loadingPost=Fe.create(i,a,u).then(o=>{if(s.disposed)return o.dispose();s.post=o});let h=l.antialias==="taa"?s.loadTemporal():e.count(xe)&&s.loadLens("motionBlur");return await Promise.all([s.loadingPost,s.needsOutputs&&s.loadOutputs(),s.effectIds.size&&s.loadEffects(),(s.computeIds.size||s.countBufferIds.size)&&s.loadComputes(),e.count(we)&&s.loadLens("depthOfField"),f.then(()=>s.prepareCorePipelines()),Promise.all([f,h]).then(()=>s.prepareMaterials()),d&&s.loadDisplayLayer(),s.lutIds.size&&s.loadTextures(),e.count(ge)&&s.loadDepthOverlay("ao"),e.count(Ue)&&s.loadDepthOverlay("volumetricFog")]),s}catch(d){throw s.dispose(),d}}shadowEntries(){return fe()}pipelineLayout(e){let i=e.map(C).join(":"),t=this.deviceCache.pipelineLayouts.get(i);return t||(t=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(i,t)),t}createLiquidBindings(e){let i=`${e?1:0}:${this.msaaCount>1?1:0}`,t=this.deviceCache.liquidBindings.get(i);if(t)return t;let a=GPUShaderStage.FRAGMENT,l=GPUShaderStage.VERTEX|a,n=[{binding:0,visibility:a,texture:{sampleType:"float"}},{binding:1,visibility:a,sampler:{type:"filtering"}},{binding:2,visibility:a,texture:{sampleType:"float"}},{binding:3,visibility:a,texture:{sampleType:"depth",multisampled:this.msaaCount>1}}];return e&&n.push({binding:4,visibility:l,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:a,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:l,sampler:{type:"filtering"}}),t=this.device.createBindGroupLayout({entries:n}),this.deviceCache.liquidBindings.set(i,t),t}createBatchLayout(e,i){let t=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];return e.length&&t.push(...this.textures.materialLayoutEntries(e)),i&&t.push({binding:i.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:t})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:i,materialLayoutEntries:t}])=>{this.disposed||(this.textures={uploads:new e(this.device),materialTextures:i,materialLayoutEntries:t})})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}shaderModule(e){let i=this.deviceCache.shaderModules,t=i.get(e);return t||(t=this.device.createShaderModule({code:_e(e)}),i.set(e,t)),t}compilePipelineAsync(e,i){let t=this.pipelines.get(e);if(t)return Promise.resolve(t);let a=this.pendingPipelines.get(e);return a||(a=this.device.createRenderPipelineAsync(i()).then(l=>(this.pipelines.set(e,l),this.pendingPipelines.delete(e),l)).catch(l=>{throw this.pendingPipelines.delete(e),l}),this.pendingPipelines.set(e,a)),a}createSkyPipeline(e,i,t){let a=t??this.shaderModule(M({},{reflect:e,environment:i?.shader}));return this.device.createRenderPipelineAsync({layout:i?this.pipelineLayout([this.sharedLayout,i.emptyLayout,i.layout]):this.deviceCache.clearLayout,vertex:{module:a,entryPoint:"skyVertex"},fragment:{module:a,entryPoint:"skyFragment",targets:[{format:this.sceneFormat}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){let e=()=>{let t=this.deviceCache.reflectionSky.get(this.sceneFormat);return t||(t=this.createSkyPipeline(!0).catch(a=>{throw this.deviceCache.reflectionSky.delete(this.sceneFormat),a}),this.deviceCache.reflectionSky.set(this.sceneFormat,t)),t},{environment:i}=this;return this.loadingReflectionSky??=Promise.all([i?i.reflectionSky??this.createSkyPipeline(!0,i.gpu):e(),this.world.nativeWorld?.(6,4)]).then(([t])=>{this.disposed||(i?i.reflectionSky=t:this.reflectionSky=t)}).catch(t=>{throw this.loadingReflectionSky=void 0,t})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let i=await e.create(this.device,this.shadowEntries(),this.laterComponents.includes(N),this.sceneFormat);if(this.disposed){i.neutral.destroy();return}for(let l of this.world.query(z))i.textureIds.add(l.get(z).texture);let[t,a]=await Promise.all([this.createSkyPipeline(!1,i),this.reflectionsEnabled?this.createSkyPipeline(!0,i):void 0,i.textureIds.size&&this.loadTextures(),this.reflectionsEnabled&&this.world.nativeWorld?.(6,4)]);this.disposed?i.neutral.destroy():this.environment={gpu:i,sky:t,reflectionSky:a}})}loadLevels(){return this.loadingLevels??=Promise.all([import("./instanceLevels.js"),this.world.nativeWorld?.(6,2)]).then(([{InstanceLevels:e}])=>{this.instanceLevels=new e(this.device)})}loadLightProbes(){return this.loadingLightProbes??=Promise.all([import("./lightProbesGpu.js"),this.loadEnvironment(),this.world.nativeWorld?.(6,1),W()]).then(async([{LightProbesGpu:e,materialProbesWGSL:i},,,t])=>{let a=await e.create(this.device,t);this.disposed||!this.environment||(this.environment.gpu.shader+=i,this.lightProbes=a)})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3|+!!this.lightProbes<<4}directionalShadows(e){let i=Array(4).fill(e(0));for(let t=1;t<Math.min(4,this.quality.maxCascades);t++)i[t]=e(t);return i}async prepareCorePipelines(){let e=this.deviceCache,i,t=()=>i??=this.shaderModule(M({})),a=this.directionalShadows(f=>this.compilePipelineAsync(`dir-shadow/${f}`,()=>V(t(),e.dirShadowLayout,f)));if(!e.coreBase){let f=t();e.coreBase=Promise.all([this.device.createRenderPipelineAsync(V(f,e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:f,entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule(Ie),entryPoint:"assign"}})]).then(([h,o,c])=>({atlasShadow:h,atlasClear:o,cluster:c})).catch(h=>{throw e.coreBase=void 0,h})}let l=`${this.msaaCount}:${this.sceneFormat}`,n=e.coreMsaa.get(l);if(!n){let f=t(),h=o=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:f,entryPoint:"depthClearVertex"},fragment:{module:f,entryPoint:"cameraClear",targets:[{format:this.sceneFormat,writeMask:o?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}});n=Promise.all([this.createSkyPipeline(!1,void 0,f),h(!1),h(!0)]).then(([o,c,p])=>({sky:o,clear:[c,p]})).catch(o=>{throw e.coreMsaa.delete(l),o}),e.coreMsaa.set(l,n)}let[u,s,d]=await Promise.all([e.coreBase,n,Promise.all(a),this.reflectionsEnabled&&this.loadReflectionSky()]);this.shadowPipelines=d,this.atlasShadowPipeline=u.atlasShadow,this.atlasClearPipeline=u.atlasClear,this.skyPipeline=this.environment?.sky??s.sky,this.clearPipelines=s.clear,this.clusterPipeline=u.cluster}currentMaterial(e){return!this.disposed&&this.nativeAssetIds.has(e.id)&&R(e.sourceId)?.version===e.version}ensureMaterialGpu(e,i){let{id:t,value:a}=e,l=this.materialGpus.get(t),n=l?.features===this.materialFeatures?l:void 0;if(n?.version===e.version&&(!i||n.skin))return n;if(a.liquid&&!a.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),t),i&&!n?.skin?void 0:n;if(X(a)&&!this.textures)return this.load(this.loadTextures(),t),i&&!n?.skin?void 0:n;let u=this.materialFeatures,s=`${t}:${e.version}:${u}:${!!i}`;if(this.pendingMaterials.has(s))return i&&!n?.skin?void 0:n;let d=this.textures?.materialTextures(a),f=this.materialBatchLayout(d?.maps),h=i?this.materialBatchLayout(d?.maps,i):void 0,o=!0,c=v=>{let y=this.pipelines.get(v);return y||(o=!1),y},p=this.materialPipelines(a,d,f,c),m=i?this.materialPipelines(a,d,h,c,i):void 0,P=v=>{let[y,B,b,U,...k]=v;if(!y)return;let I=[];for(let q of k){if(!q)return;I.push(q)}return[y,B,b,U,...I]},w=o?P(p):void 0,S=o&&m?P(m):void 0;if(o&&w&&(!i||S)){let v=this.installMaterialGpu(e,w,f,d?.maps,l?.uniform);if(i&&S&&h){let[y,B,b,U,...k]=S;v.skin={scene:y,reflection:B,motion:b,display:U,shadows:k,layout:h}}return v}let G=(v,y)=>this.compilePipelineAsync(v,y),L=Promise.all([Promise.all(this.materialPipelines(a,d,f,G)),i&&h?Promise.all(this.materialPipelines(a,d,h,G,i)):void 0]).then(([v,y])=>{if(!this.currentMaterial(e)||this.materialFeatures!==u)return;let B=this.installMaterialGpu(e,v,f,d?.maps,this.materialGpus.get(t)?.uniform);if(y&&h){let[b,U,k,I,...q]=y;B.skin={scene:b,reflection:U,motion:k,display:I,shadows:q,layout:h}}}).finally(()=>{this.pendingMaterials.delete(s)});return this.pendingMaterials.set(s,L),this.load(L,t),i&&!n?.skin?void 0:n}oceanBindings(){return this.oceanSurface??=qe(this.device,this.createLiquidBindings(!0)),this.oceanSurface.gpu}loadOcean(){return this.loadingOcean??=Promise.resolve().then(async()=>{if(this.disposed)return;let e=this.oceanBindings(),[{OceanWaves:i}]=await Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)]);if(this.disposed)return;let t=await i.create(this.device,e);this.disposed?t.dispose():this.ocean=t}).catch(e=>{throw this.loadingOcean=void 0,e})}async prepareMaterials(){let e=this.deviceCache.surfaces.collect(this.nativeAssetIds);await Promise.all([e.some(({asset:i})=>i.value.ocean)&&this.loadOcean(),...e.map(async({id:i,asset:t})=>{if(i!==t.id)return;X(t.value)&&await this.loadTextures(),t.value.liquid&&!t.value.ocean&&await this.loadLiquidShade();let a=this.textures?.materialTextures(t.value),l=this.materialBatchLayout(a?.maps),n=await Promise.all(this.materialPipelines(t.value,a,l,(u,s)=>this.compilePipelineAsync(u,s)));this.currentMaterial(t)&&this.installMaterialGpu(t,n,l,a?.maps)})])}materialBatchLayout(e=[],i){if(!e.length&&!i)return;let t=[i?"skin":"",...e.map(l=>l.kind!=="buffer"&&l.slot?`${l.kind}+`:l.kind)].join("/"),a=this.texturedLayouts.get(t);return a||this.texturedLayouts.set(t,a=this.createBatchLayout(e,i)),a}materialPipelines(e,i,t,a,l){let n=[...pe,...l?[l.skinVertexLayout]:[],...e.instances?.levels?[dt]:[]],u=this.environment?.gpu,s=e.cameraMaterial,d=(c,p=!1)=>{let m=!c&&(!!e.liquid||e.transmission>0),P=M(e,{reflectionBound:m,reflect:c,multisampled:this.msaaCount>1,maps:i,skin:l,liquidShade:this.liquidShade,environment:u?.shader,areaLight:this.areaLight,display:p,pair:i?void 0:this.deviceCache.surfaces.get(e)?.pair}),w=m&&(e.ocean?this.oceanBindings().layout:this.liquidBindings),S=s?.format??(p?He:this.sceneFormat),G=c||s?.format?1:this.msaaCount,L=[e.alpha,e.shading,c,p,S,e.liquid,e.depthWrite,e.doubleSided,G,C(t??this.batchLayout),C(u?.layout??this.shadowLayout),w?C(w):0,P].join("/");return a(L,()=>{let v=t||w||u?this.pipelineLayout([this.sharedLayout,t??this.batchLayout,u?.layout??this.shadowLayout,...w?[w]:[]]):this.materialLayout,y=this.shaderModule(s?.code?.(P)??P);return{layout:v,vertex:{module:y,entryPoint:"vertexMain",buffers:n},fragment:{module:y,entryPoint:e.shading==="lit"?"litMain":"unlitMain",targets:[{format:S,blend:s?.format?void 0:ct(e.alpha)}]},primitive:{topology:"triangle-list",cullMode:e.doubleSided?"none":"back",frontFace:c?"cw":"ccw"},depthStencil:{format:"depth32float",depthWriteEnabled:e.depthWrite,depthCompare:"less"},multisample:{count:G}}})},f=(e.alpha==="opaque"||e.alpha==="mask")&&e.transmission===0,h=this.effects?.postPipelines.motion,o;if(h&&f&&e.depthWrite&&!s){let c=M(e,{pass:"motion",maps:i,skin:l});o=a(`motion/${e.doubleSided}/${this.msaaCount}/${C(t??this.batchLayout)}/${c}`,()=>h.material(c,this.sharedLayout,t??this.batchLayout,n,e.doubleSided,this.msaaCount))}return[d(!1),this.reflectionsEnabled&&f&&!e.liquid?d(!0):void 0,o,e.tonemapped||s?void 0:d(!1,!0),...!s&&(e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||l))?this.materialShadows(e,i,t,a,n,l):[]]}materialShadows(e,i,t,a,l,n){let u=M(e,{pass:"shadow",maps:i,skin:n}),s,d=t??this.batchLayout,f=t?this.pipelineLayout([this.sharedLayout,d]):this.deviceCache.dirShadowLayout,h=t?this.pipelineLayout([this.sharedLayout,d,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,o=C(d),c=p=>a(`shadow/${e.alpha}/${p}/${o}/${u}`,()=>V(s??=this.shaderModule(u),p===4?h:f,p,e.alpha==="mask",l));return[...this.directionalShadows(c),c(4)]}installMaterialGpu(e,[i,t,a,l,...n],u,s,d=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})){let f=e.value;this.writeMaterialUniform(d,f);let h={version:e.version,features:this.materialFeatures,uniform:d,scenePipeline:i,reflectionPipeline:t,motion:a,displayPipeline:l,shadowVariants:n,layout:u,maps:s,alpha:f.alpha,liquid:!!f.liquid||f.transmission>0,ocean:!!f.ocean,sort:f.sort};return this.materialGpus.set(e.id,h),h}writeMaterialUniform(e,i){let t=new Float32Array(28);t[0]=i.color[0],t[1]=i.color[1],t[2]=i.color[2],t[3]=i.color[3],t[4]=i.emissive[0],t[5]=i.emissive[1],t[6]=i.emissive[2],t[7]=i.alphaCutoff,t[8]=i.roughness,t[9]=i.metalness,t[10]=this.deviceCache.surfaces.get(i)?.index??0,t[11]=i.alpha==="multiply"?1:0,t[12]=i.normalScale??1,t[13]=i.gltf?.strength??1,t[14]=i.clearcoatRoughness,t[16]=i.transmission,t[17]=i.ior,t[18]=i.thickness,t[19]=i.clearcoat,t[20]=i.attenuationColor[0],t[21]=i.attenuationColor[1],t[22]=i.attenuationColor[2],t[23]=Number.isFinite(i.attenuationDistance)?i.attenuationDistance:0,t[24]=((i.ior-1)/(i.ior+1))**2*i.specular,t[25]=i.environmentIntensity,t[26]=i.specular,this.device.queue.writeBuffer(e,0,t)}ensureMeshGpu(e){if(!R(e))return;let t=be.resolve(e);if(!t)return;let a=t.value,l=this.meshBuffers.get(t.id),n=l?.version===t.record.version?l:void 0,u=a.skin&&Te.animated?.has(this.world);if(n&&(!u||n.skin))return n;u&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(P=>{this.disposed||(this.skinGpu=P)}),this.load(this.loadingSkinGpu,x));let s=u&&a.skin?this.skinGpu?.skinBuffer(this.device,a.skin,a.vertices.length/9):void 0;if(n)return n.skin=s,Y(t.id,t.record.gpu+(s?.size??0)),n;let d=this.device.createBuffer({size:Math.max(36,a.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(d,0,a.vertices);let f=this.device.createBuffer({size:Math.max(4,a.indices.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(f,0,a.indices);let h=Ve(a),o=this.defaultAttrsBuffer,c=0;h&&(o=this.device.createBuffer({size:Math.max(K,h.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(o,0,h),c=h.byteLength);let p=a.vertices.byteLength+a.indices.byteLength+c+(s?.size??0),m={vertices:d,attrs:o,indices:f,count:a.indices.length,radius:a.radius,skin:s,version:t.record.version};return this.meshBuffers.set(t.id,m),Y(t.id,p),m}requestAsset(e){if(this.nativeAssetIds.has(e))return!1;let i=R(e)?.kind;return i==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.loadingPost&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):i==="compute"?this.computeIds.has(e)?!1:(this.computeIds.add(e),this.loadingPost&&!this.loadingComputes?this.load(this.loadComputes(),e):this.loadingPost&&!this.textures&&this.computes?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):i==="buffer"?this.countBufferIds.has(e)?!1:(this.countBufferIds.add(e),this.loadingPost&&!this.loadingComputes&&this.load(this.loadComputes(),e),!0):i!=="mesh"&&i!=="material"&&i!=="renderTarget"?!1:(this.nativeAssetIds.add(e),i==="renderTarget"&&(this.needsOutputs=!0,this.loadingPost&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadComputes(){return this.loadingComputes??=Promise.all([import("./computeGpu.js"),W(),this.world.nativeWorld?.(6,2)]).then(async([{ComputeGpu:e},i])=>{if(this.disposed)return;let t=new e(this.device,this.msaaCount>1,this.world,i);this.computes=t,!this.textures&&t.needsTextures(this.computeIds)&&await this.loadTextures()})}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount,this.world))})}loadCameraMaterials(){return this.loadingCameraMaterials??=Promise.all([import("./cameraMaterial.js"),this.world.nativeWorld?.(6,1)]).then(([{CameraMaterials:e}])=>{this.cameraMaterials=new e})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:i})=>i(this.device,this.msaaCount,this.sceneFormat)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:i})=>i(this.device,this.msaaCount,M({}),this.sharedLayout,this.shadowLayout,this.sceneFormat))]).then(([,i])=>{this.disposed?i.uniform.destroy():this.depthOverlays[e]=i})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),W(),this.world.nativeWorld?.(6,1),this.loadingPost]).then(async([{EffectGpu:e},i])=>{if(this.disposed)return;let t=await e.create(this.device,this.post,this.outputFormat,this.msaaCount>1,i);this.disposed||(this.effects=t,await Promise.all([t.prepare(this.effectIds),t.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let i=this.effects;!i||this.disposed||(e==="depthOfField"?await i.loadDepthOfField():i.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:t})=>t(this.device,i,this.quality.antialias==="taa")))})}async loadTemporal(){let[{temporalGpu:e}]=await Promise.all([import("./temporalGpu.js"),this.loadLens("motionBlur")]),i=this.effects,t=i?.postPipelines.motion;t&&(i.postPipelines.temporal=await e(this.device,i,t.input,this.outputFormat))}requestNativeAssets(e){if(!e?.length)return this.assetsChanged;let i=this.assetsChanged;for(let t of e)if(t===0&&this.oceanSurface)this.loadingOcean||this.load(this.loadOcean(),x);else if(t===1||t===4){let a=t===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(a),x)}else if(t===2)this.load(this.loadEnvironment(),x);else if(t===3)this.load(this.loadAreaLights(),x);else if(t===5||t===6){let a=t===5?"depthOfField":"motionBlur";this.load(this.loadLens(a),x)}else if(t===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),x);else if(t===8)this.load(this.loadCameraMaterials(),x);else if(t===9)this.load(this.loadLightProbes(),x);else if(t===10&&!this.occlusion)this.load(Promise.all([import("./occlusionGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{occlusionGpu:a}])=>a(this.device,this.msaaCount>1)).then(a=>{this.occlusion=a}),x);else if(R(t)?.kind==="texture"){let a=this.environment?.gpu;if(a){for(let l of this.world.query(z))if(l.get(z).texture===t){a.textureIds.has(t)||(a.textureIds.add(t),this.textures||this.load(this.loadTextures(),t),i=!0);break}if(a.textureIds.has(t))continue}if(this.lutIds.has(t))continue;this.lutIds.add(t),this.textures||this.load(this.loadTextures(),t),i=!0}else this.requestAsset(t)&&(i=!0);return i}nativeAssets(){this.assetsChanged=!1;let e=[];for(let o of this.nativeAssetIds){if(R(o)?.kind!=="mesh")continue;let c=this.ensureMeshGpu(o);c&&e.push({id:o,vertices:c.vertices,attrs:c.attrs,indices:c.indices,count:c.count,radius:c.radius,lods:ke(o),skin:c.skin})}let i=[],t=this.cameraMaterials?.variants,a=this.lightProbes?.surveys;if(t)for(let o of t.values())this.nativeAssetIds.delete(o);if(a)for(let o of a.values())this.nativeAssetIds.delete(o);let l=[...this.cameraMaterials?.assets(this.world,this.nativeAssetIds)??[],...this.lightProbes?.materials(this.nativeAssetIds)??[]];E(t,this.nativeAssetIds),E(a,this.nativeAssetIds);let n=this.textures?.uploads,u=e.some(o=>o.skin)?this.skinGpu:void 0;for(let{id:o,asset:c}of this.deviceCache.surfaces.collect(this.nativeAssetIds)){let p=this.ensureMaterialGpu(c,u);if(!p)continue;let m=c.value,P=(p.alpha==="opaque"||p.alpha==="mask")&&!p.liquid,w=n&&p.maps?.map(L=>n.bind(L,v=>this.requestAsset(v)));if(w?.includes(void 0))continue;let S;if(m.instances?.levels&&!m.cameraMaterial&&(S=this.instanceLevels?.get(m.instances.place,this.textures?.materialTextures(m),L=>this.load(L,o)),!S)){!this.instanceLevels&&!this.loadingLevels&&this.load(this.loadLevels(),o);continue}let G={id:o,opaque:P,liquid:p.liquid,ocean:p.ocean,depthWrite:m.depthWrite,shadows:P&&!m.cameraMaterial,displaced:!!m.vertex,defaultMaterial:o===x,sort:p.sort,scene:p.scenePipeline,reflection:p.reflectionPipeline,motion:p.motion,display:p.displayPipeline,shadowVariants:p.shadowVariants,skin:u&&p.skin,uniform:p.uniform,layout:p.layout,maps:w,levels:S};i.push(G)}e.sort((o,c)=>o.id-c.id);let s=o=>o.opaque?0:o.liquid?1:2;i.sort((o,c)=>s(o)-s(c)||o.sort-c.sort||o.id-c.id);let d=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},f=[];if(n)for(let o of this.lutIds){let{view:c,sampler:p}=n.get({id:o,kind:"3d",srgb:!1});R(o)?.state==="ready"&&f.push({id:o,group:this.post.lutGroup(c,p)})}let h=this.effects?.assets(this.effectIds,n,o=>this.requestAsset(o),(o,c)=>this.load(o,c));return i.some(o=>o.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),x),{meshes:e,materials:i,skinned:!!u,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:d,luts:f,...this.depthOverlays,effects:h,computes:this.computes?.assets(this.computeIds,this.countBufferIds,n,o=>this.outputs?.view(o),(o,c)=>this.load(o,c)),cameraMaterials:l.length?l:void 0,effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,occlusion:this.occlusion,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(n),lightProbes:this.lightProbes?.pipelines,sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,i=this.quality.antialias==="taa"?this.sceneFormat:this.outputFormat,t=e.displayLayers.get(i);if(!t){let a=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),l={srcFactor:"one",dstFactor:"one-minus-src-alpha"};t=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:a,entryPoint:"cover"},fragment:{module:a,entryPoint:"over",targets:[{format:i,blend:{color:l,alpha:l}}]}}).catch(n=>{throw e.displayLayers.delete(i),n}),e.displayLayers.set(i,t)}return Promise.all([t,this.world.nativeWorld?.(6,4)]).then(([a])=>{this.disposed||(this.displayLayer=a)}).catch(a=>{throw this.loadingDisplayLayer=void 0,a})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:ee,maxBatches:this.maxBatches,frameStride:te,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,sunShadow16:!0,hdr11:this.sceneFormat==="rg11b10ufloat",...this.nativeAssets()}}nativeTargets(e,i){return(!this.backing||this.size[0]!==e||this.size[1]!==i)&&(this.backing?.dispose(),this.size=[e,i],this.backing=this.post.createTargets(e,i,this.msaaCount),this.computes&&this.outputs&&Q(x)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}dispose(){this.disposed=!0,this.deviceCache.renderers.delete(this),this.unsubEvict(),this.unsubAsset(),E(this.cameraMaterials?.variants),E(this.lightProbes?.surveys),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())e.vertices.destroy(),e.attrs!==this.defaultAttrsBuffer&&e.attrs.destroy(),e.indices.destroy(),e.skin?.destroy();for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{le as Renderer,j as SurfaceSlots,ut as asError};
