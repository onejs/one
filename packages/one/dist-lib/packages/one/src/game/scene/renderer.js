import E from"typegpu";import*as P from"typegpu/data";import{gpuDevice as we}from"../../platform/gpuDevice.js";import{markUploaded as te,onAssetEvict as xe,recordOf as z,release as be,touchAsset as ie}from"../assets.js";import{watchAssetReferences as Se}from"../world.js";import{AmbientOcclusion as Ge,AreaLight as Le,Camera as F,ColorGrade as re,DepthOfField as ke,meshStore as Ue,MotionBlur as Be,OrthographicCamera as Re,PerspectiveCamera as Me,PlanarReflection as Ce,renderMaterial as he,ScreenSpaceReflections as me,standard as k,VolumetricFog as ze,meshLods as Te}from"./components.js";import{Compute as qe}from"./compute.js";import{Atmosphere as _,LightProbes as X,ReflectionProbe as H,Skybox as A}from"./environment.js";import{fogWGSL as Ee}from"./fog.js";import{sceneHooks as Ae}from"./input.js";import{CLUSTER_COUNT as ae,CLUSTER_X as I,CLUSTER_Y as D,CLUSTER_Z as Ie,clusterShader as $e}from"./lighting.js";import{lightingWGSL as Q}from"./lightingWGSL.js";import{createOceanSurface as Oe,spectralSurface as Fe}from"./oceanSurface.js";import{maxHdr as De,PostStack as Ve,resolveHdrFormat as We}from"./post.js";import{resolveQuality as Ne}from"./quality.js";import{attributeStride as J,LightInput as je,packVertexAttributes as _e,Surface as Y,SurfaceInput as ve,VertexInput as Xe,VertexOutput as He}from"./surface.js";import{unrollLoops as Ye}from"./unrollLoops.js";import{billboardBit as Ke,entityIndexMask as Ze}from"./visibility.js";var Qe="rgba8unorm",se=256,ne=1024,Je=64,oe=268435456,et=536870912,tt=196,V=[qe,X,me],it=[_,H],rt=(r,e,t,i=!1)=>`
${Q.structs}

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
  ${t?.skinInputs??""}
  ${r.instances?.levels?"@location(9) slot: u32,":""}
}
${e?`var<private> particle: ${e};`:""}

struct VertexOut {
  @builtin(position) clip: vec4f,
  @location(0) world: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec4f,
  @location(3) emissive: f32,
  ${r.decal?`@location(4) @interpolate(flat) local: vec3f,
  @location(5) @interpolate(flat) decalRow0: vec3f,
  @location(6) @interpolate(flat) decalRow1: vec3f,
  @location(7) @interpolate(flat) decalRow2: vec3f,`:`@location(4) local: vec3f,
  @location(5) @interpolate(flat) localEye: vec3f,
  @location(6) oceanDomain: vec2f,
  @location(7) @interpolate(flat) seaLevel: f32,`}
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
  let e = entry & ${Ze}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${Ke}u) != 0u) {
    let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
    let up = normalize(vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y));
    let facing = mat3x3f(right, up, cross(right, up));
    out.world = facing * (position * s) + p;
    out.normal = normalize(facing * (normal / max(abs(s), vec3f(1e-5))));
    if (vertexHook || decalOutput) {
      out.local = position;
      out.transform = mat4x4f(vec4f(facing[0] * s.x, 0.0), vec4f(facing[1] * s.y, 0.0), vec4f(facing[2] * s.z, 0.0), vec4f(p, 1.0));
    }
    if (volumeOutput) { out.localEye = (transpose(facing) * (eyePosition() - p)) / s; }
    return out;
  }
  let q = vec4At(capacity * 3u, e);
  out.world = rotate(q, position * s) + p;
  out.normal = normalize(rotate(q, normal / max(abs(s), vec3f(1e-5))));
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

${t?.skinShader??""}

${i?"fn geometryVertex(in: VertexIn, instance: u32)":"@vertex fn vertexMain(in: VertexIn, @builtin(instance_index) instance: u32)"} -> VertexOut {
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
  ${r.decal?`let da = placed.transform[0].xyz;
  let db = placed.transform[1].xyz;
  let dc = placed.transform[2].xyz;
  let det = dot(da, cross(db, dc));
  let invDet = select(1.0 / det, 0.0, abs(det) < 1e-12);
  out.decalRow0 = cross(db, dc) * invDet;
  // carry the projector origin until projectDecal reconstructs the local hit.
  out.local = placed.transform[3].xyz;
  out.decalRow1 = cross(dc, da) * invDet;
  out.decalRow2 = cross(da, db) * invDet;`:`out.local = in.position;
  out.localEye = placed.localEye;
  out.oceanDomain = placed.world.xz;
  out.seaLevel = placed.world.y;`}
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
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${oe}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${oe}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), skip));
}
`,ee=`let view = normalize(eyePosition() - in.world);
  let screen = (in.clip.xy - frame.viewportOrigin.xy) / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, n, view, screen);`;function at(r,e){let t=r==="r32uint"?"vec4u":"vec4f";return`
@fragment fn ${e?"litMain":"unlitMain"}(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) ${t} {
  let n = normalize(in.normal)${e?" * select(-1.0, 1.0, front)":""};
  ${ee}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  return ${t}(surf.color);
}
`}var st=(r,e,t,i)=>`
${e??""}
${t??""}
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

fn envBrdf(ndv: f32, roughness: f32) -> vec2f {
  let r = roughness * vec4f(-1.0, -0.0275, -0.572, 0.022) + vec4f(1.0, 0.0425, 1.04, -0.04);
  let a = min(r.x * r.x, exp2(-9.28 * ndv)) * r.x + r.y;
  return vec2f(-1.04, 1.04) * a + r.zw;
}

// Lagarde & de Rousiers specular occlusion: keeps unoccluded surfaces intact while
// preventing shaded crevices and interiors from leaking bright outdoor sky reflections
fn specularOcclusion(ndv: f32, ao: f32, roughness: f32) -> f32 {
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

// a screen hit already contains scene radiance. sky intensity only scales misses.
fn reflectionLight(in: VertexOut, ray: vec3f, n: vec3f, view: vec3f, roughness: f32, reflected: vec4f) -> vec3f {
  ${i?`let hit = traceSsr(in.world, ray, n, view, roughness, in.clip.xy);
  if (hit.a >= 1.0) { return hit.rgb; }`:"let hit = vec4f(0.0);"}
  let local = reflected * (1.0 - smoothstep(0.24, 0.62, roughness));
  var light = local.rgb;
  let gain = (1.0 - local.a) * frame.displayParams.z;
  if (gain > 0.0) {
    light += envLight(ray, min(1.3, roughness * roughness * 1.6), in.world) * gain;
  }
  return mix(light, hit.rgb, hit.a);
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
  let vis = visSmithGGX(ndv, ndl, roughness);
  // Turquin multi-scattering energy compensation restores rough-surface microfacet bounces
  let dfg = envBrdf(ndv, roughness);
  let energyComp = vec3f(1.0) + f0 * (1.0 / max(dfg.x + dfg.y, 0.05) - 1.0);
  let spec = d * vis * f * energyComp;
  let kd = (vec3f(1.0) - f) * (1.0 - metalness);
  let diff = kd * albedo / PI;
  return (diff + spec) * radiance * ndl;
}

${Q.shadows}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vp = frame.view * vec4f(world, 1.0);
  let depth = max(-vp.z, frame.clusterParams.x);
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let zNorm = clamp(log(depth / near) / log(far / near), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${Ie}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${I})), ${I-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${D})), ${D-1}u);
  return cx + cy * ${I}u + cz * ${I*D}u;
}

@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${r.decal?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`:`let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`}
  ${ee}
  let sn = normalize(surf.normal);
  let du = dpdx(sn);
  let dv = dpdy(sn);
  let normalKernel = min(0.3 * (dot(du, du) + dot(dv, dv)), 0.2);
  ${r.decal?"if (!decalHit.valid || surf.color.a <= 0.001) { discard; }":""}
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
  let receivesShadow = (in.entityFlags & ${et}u) == 0u;

  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * (1.0 - metalness * 0.85) * hemiColor * (frame.ambient.w / PI) * surf.occlusion;
  ${e?.includes("fn bouncedLight(")?`let glossy = roughness < 0.62 || (coat > 0.0 && coatRoughness < 0.62);
  let indirect = bouncedLight(in.world, sn, vec4f(reflect(-view, sn), select(0.0, 1.0, glossy)));
  let reflected = indirect.glossy;
  let covered = indirect.coverage;
  let bounced = indirect.diffuse.rgb / PI;
  radiance *= 1.0 - indirect.diffuse.a;`:"let covered = 0.0; let reflected = vec4f(0.0); let bounced = vec3f(0.0);"}

  if (frame.displayParams.y + frame.displayParams.z + covered${i?" + ssrFrame.params.x":""} > 0.0) {
    let ndv = max(dot(sn, view), 0.0);
    let ab = envBrdf(ndv, roughness);
    let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
    let f90 = mix(matUniform.response.z, 1.0, metalness);
    let fssEss = f0 * ab.x + ab.y * f90;
    let ems = max(1.0 - (ab.x + ab.y), 0.0);
    let fAvg = f0 + (1.0 - f0) / 21.0;
    let fms = fssEss * fAvg / max(vec3f(1.0) - fAvg * ems, vec3f(0.05));
    let fmsEms = fms * ems;
    let kD = albedo * (1.0 - metalness) * max(vec3f(1.0) - fssEss - fmsEms, vec3f(0.0));
    let reflDir = reflect(-view, sn);
    let horizon = clamp(1.0 + dot(reflDir, n), 0.0, 1.0);
    let diffOcc = surf.occlusion * matUniform.response.y;
    let specOcc = specularOcclusion(ndv, surf.occlusion, roughness) * (horizon * horizon) * matUniform.response.y;
    var envDiff = bounced;
    let skyGain = (1.0 - covered) * frame.displayParams.y;
    if (skyGain > 0.0) { envDiff += envLight(sn, 1.3, in.world) * skyGain; }
    let envSpec = reflectionLight(in, reflDir, sn, view, roughness, reflected);
    radiance += kD * envDiff * diffOcc + (fssEss * envSpec + fmsEms * envDiff) * specOcc;
    if (coat > 0.0) {
      let coatRefl = reflect(-view, n);
      let coatOcc = specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y;
      coated += reflectionLight(in, coatRefl, n, view, coatRoughness, reflected) * coatOcc;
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
      ${t?`if (light.outerKindShadowLayers.y >= 2u) {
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
`,nt=r=>`
${Ee}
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

fn finish(rgb: vec3f, world: vec3f) -> vec3f {
  let eye = eyePosition();
  let offset = world - eye;
  let amount = fogAmount(offset, eye, frame.fogColorNear.w, frame.fogParams, frame.camera.w);
  if (amount <= 0.0) { return rgb; }
  return mix(rgb, fogRadianceFor(normalize(offset)), amount);
}

${r?`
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
  let angleMask = smoothstep(${r.angleFade}, ${Math.min(r.angleFade+.25,.99)}, abs(dot(surfN, projUp)));
  let edgeBorder = ${Math.max(r.edgeFade,.001)};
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
`:""}

@fragment fn unlitMain(inArg: VertexOut) -> @location(0) vec4f {
  ${r?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  let n = in.normal;`:`let in = inArg;
  if (volumeOutput) {
    let ray = normalize(in.local - in.localEye);
    let integrated = volumeScatter(in.color, in.local, ray, frame.camera.w);
    if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
    let scale = frame.displayParams.x;
    return blendColor(vec4f(integrated.rgb * scale, integrated.a * (1.0 - mist(in.world) * 0.72)));
  }
  let n = normalize(in.normal);`}
  ${ee}
  ${r?"if (!decalHit.valid || surf.color.a <= 0.001) { discard; }":""}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
  if (matUniform.pbr.w > 0.5) { return vec4f(surf.color.rgb * surf.color.a, surf.color.a); }
  let scale = frame.displayParams.x;
  return blendColor(shade((surf.color.rgb * (1.0 + in.emissive) + surf.emissive) * scale, surf.color.a, in, surf.normal, view));
}
`,ot=r=>`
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
    rgb = mix(rgb, fogRadianceFor(ray), air * (1.0 - smoothstep(-0.02, 0.28, ray.y)));
  }
  let opacity = select(1.0, 0.0, reflectionPass);
  return vec4f(rgb, opacity);
}
`,lt=`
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
`,ct=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,dt=r=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${r?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,ut=`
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
`,ft=`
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
`,W={volume:E.fn([P.vec4f,P.vec3f,P.vec3f,P.f32],P.vec4f)`(c, p, r, t) { return c; }`,liquid:E.fn([P.vec4f,P.vec3f,P.vec3f,P.vec3f,P.f32,P.f32],P.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:E.fn([P.vec3f,P.f32],P.vec3f)`(w, t) { return vec3f(0.0); }`},ye=E.fn([ve],Y)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:Y}),le=new Map,pt=1,ce=new WeakMap;function T(r){let e=ce.get(r);return e===void 0&&(e=pt++,ce.set(r,e)),e}var de=new WeakMap;function ht(r){if(!r)return"";let e=de.get(r);return e===void 0&&(e=E.resolve([r],{names:"random"}),de.set(r,e)),e}var K=class extends WeakMap{byLight=new Map;collect(e){let t=[],i=new Map;for(let a of e){if(z(a)?.kind!=="material")continue;let o=he(a);if(!o)continue;t.push({id:a,asset:o});let n=o.value;if(this.has(n)||n.shading!=="lit"||n.alpha!=="opaque"||!n.depthWrite||!n.tonemapped||n.transmission>0||n.cameraMaterial||n.volume||n.liquid||n.ocean||n.decal||n.vertex||n.instances||n.particles||Z(n))continue;let d=this.byLight.get(n.light);d||this.byLight.set(n.light,d=new Map);let s=Number(n.doubleSided)+(n.clearcoat?2:0),f=`${s}\0${ht(n.surface)}`,p=d.get(f);if(!p){let l=i.get(n.light);l||i.set(n.light,l=[]);let c=l[s],u=n.surface??ye;c?(c.second=u,l[s]=void 0,p={pair:c,index:1}):(p={pair:{first:u},index:0},l[s]=p.pair),d.set(f,p)}this.set(n,p)}return t}},ue=new WeakMap;function ge(){let r=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:r,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:r,sampler:{type:"comparison"}},{binding:2,visibility:r,texture:{sampleType:"depth"}},{binding:3,visibility:r|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function mt(r){let e=ue.get(r);if(e)return e;let t=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,i=r.createBindGroupLayout({entries:[{binding:0,visibility:t,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:tt*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),a=r.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:t,buffer:{type:"uniform"}}]}),o=r.createBindGroupLayout({entries:ge()}),n=r.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),d=r.createPipelineLayout({bindGroupLayouts:[i,a,o]}),s=r.createPipelineLayout({bindGroupLayouts:[i,a]}),f=r.createPipelineLayout({bindGroupLayouts:[i,a,n]}),p=r.createPipelineLayout({bindGroupLayouts:[i]}),l=r.createSampler({minFilter:"linear",magFilter:"linear"}),c=r.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),u=r.createBuffer({size:J*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),h={renderers:new Set,surfaces:new K,shaderModules:new Map,sharedLayout:i,batchLayout:a,shadowLayout:o,atlasTileReadLayout:n,materialLayout:d,dirShadowLayout:s,atlasShadowLayout:f,clearLayout:p,reflectionSampler:l,shadowSampler:c,defaultAttrsBuffer:u,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,compiling:[],coreMsaa:new Map,reflectionSky:new Map,displayLayers:new Map};return r.lost.then(y=>{if(y.reason!=="destroyed")for(let w of h.renderers)w.onError(new Error(`WebGPU device lost: ${y.message}`))}),ue.set(r,h),h}function q(r,{pass:e,reflectionBound:t=!1,reflect:i=!1,multisampled:a=!0,maps:o,skin:n,liquidShade:d="",environment:s,areaLight:f,survey:p="",ssr:l,display:c=!1,pair:u}={}){if(e){let{vertex:G,particles:$,instances:O}=r;r={vertex:G,particles:$,instances:O}}let h=!!r.ocean,y=!!r.decal,w=!!r.liquid||(r.transmission??0)>0||y,x=r.particles&&o?o.maps.length-1:-1,m=x<0?void 0:`particle = data${x}[instance];${r.particles?.placement}`,g=u?.first??r.surface,b=`
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${r.alpha==="mask"};
const reflectionPass: bool = ${i};
const generatedBatch: bool = ${!!(r.instances||r.particles)};
const vertexHook: bool = ${!!r.vertex};
const volumeOutput: bool = ${!!r.volume};
const decalOutput: bool = ${!!r.decal};
${rt(r,x<0?void 0:`Element${x}`,n,e==="motion")}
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
  if (vertexHook || decalOutput) {
    placed.local = ${n?"local.position":"in.position"};
    placed.transform = placed.transform * m;
  }
  return placed;
`:`return place(${n?"local.position, local.normal":"in.position, in.normal"}, instance);`)}
}
${o?.declarations??""}
fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${r.vertex?"userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))":"VertexOutput(placed.world, placed.normal, in.custom)"};
}
fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${r.vertex?"materialVertex(in, placed, instanceCustom(placed.entity)).world":"placed.world"};
}
@fragment fn shadowMask(in: ShadowVertex) {
  if (${o?.alpha??"in.alpha"} < matUniform.emissive.w) { discard; }
}
${h&&t&&Fe||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
`,S=r.shading!=="unlit"||r.cameraMaterial||w&&!y,v=r.cameraMaterial,R=e?"":v?.format&&!v.code?at(v.format,r.shading==="lit"):`
${S?st(r,s,f,l):""}
${nt(r.decal)}
${!r.shading||h?ot(s):""}
fn blendColor(color: vec4f) -> vec4f {
  ${c?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`:`let rgb = clamp(color.rgb, vec3f(0.0), vec3f(${De}.0));`}
  return ${r.alpha==="premultiplied"?"vec4f(rgb * color.a, color.a)":"vec4f(rgb, color.a)"};
}
${t?lt:""}
${t&&w?dt(a):""}
${t&&w&&!y?h?ft:r.liquid?d:ut:ct}
`,L=e?b:`
${b}
${R}
${o?.normalFunction??""}
fn evalSurface(in: VertexOut, n: vec3f, view: vec3f, screen: vec2f) -> Surface {
  ${o?.orm??"let orm = vec3f(1.0);"}
  let input = SurfaceInput(
    ${o?.color??"in.color"}, in.world, in.local, ${o?.normal??"n"}, n, view, in.uv, in.custom,
    frame.camera.w, matUniform.pbr.x * orm.g, matUniform.pbr.y * orm.b,
    screen, in.instanceCustom, ${o?.emission??"matUniform.emissive.rgb"}, ${o?.occlusion??"1.0"}
  );
  ${u?.second?"if (matUniform.pbr.z == 1.0) { return secondSurface(input); }":""}
  return userSurface(input);
}
${p}
`,B=[r.vertex,r.instances?.place,r.volume,r.liquid,r.ocean,g,u?.second,r.light,...o?.maps.flatMap(G=>G.kind==="buffer"?[G.data.data]:[G.slot?.texture,G.slot?.sampler])??[]],U=le.get(L)??[],M=U.find(({keys:G})=>G.every(($,O)=>$===B[O]));if(M)return M.code;let C=E.resolve({names:"random",config:o?.config,externals:{...o?.externals,Surface:Y,SurfaceInput:ve,LightInput:je,VertexInput:Xe,VertexOutput:He,...r.vertex&&{userVertex:r.vertex},...r.instances&&{instancePlacement:r.instances.place},volumeScatter:r.volume??W.volume,liquidSurface:r.liquid??W.liquid,oceanShoal:r.ocean??W.ocean,userSurface:g??ye,...u?.second&&{secondSurface:u.second},...r.light&&{userLight:r.light}},template:L});return U.push({keys:B,code:C}),le.set(L,U),C}function vt(r){switch(r){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var Pe=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:J,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}],yt={arrayStride:4,stepMode:"instance",attributes:[{shaderLocation:9,offset:0,format:"uint32"}]};function N(r,e,t,i=!1,a=Pe){return{layout:e,vertex:{module:r,entryPoint:t===4?"atlasShadowMain":"shadowMain",buffers:a,constants:t===4?void 0:{shadowLayer:t}},fragment:i?{module:r,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:t===4?"depth32float":"depth16unorm",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function gt(r){for(let t=0;t<r.length;t++)if(r[t]>65535)return r;let e=new Uint16Array(r.length+r.length%2);return e.set(r),e}function fe(r,e){if(r)for(let[t,i]of r)e?.has(i)||(r.delete(t),be(i))}function Z(r){return r.colorTexture||r.ormTexture||r.normalTexture||r.detailNormalTexture||r.emissiveTexture||r.gltf?.occlusion||r.textures?.length||r.buffers?.length||r.particles}var Pt=r=>r instanceof Error?r:new Error(String(r)),j=()=>import("./sceneLights.js").then(({sceneLights:r})=>r(Q)),pe=class r{constructor(e,t,i,a,o){this.device=e;this.outputFormat=i;this.sceneFormat=a;this.world=o;this.quality=t,this.msaaCount=t.msaa;let n=V.findLastIndex(s=>o.count(s))+1;this.laterComponents=V.slice(0,n),this.unusedComponents=[...V.slice(n),...it.filter(s=>!o.count(s))];let d=mt(e);this.deviceCache=d,this.sharedLayout=d.sharedLayout,this.batchLayout=d.batchLayout,this.shadowLayout=d.shadowLayout,this.atlasTileReadLayout=d.atlasTileReadLayout,this.materialLayout=d.materialLayout,this.reflectionSampler=d.reflectionSampler,this.shadowSampler=d.shadowSampler,this.defaultAttrsBuffer=d.defaultAttrsBuffer,this.texturedLayouts=d.texturedLayouts,this.pipelines=d.pipelines,this.pendingPipelines=d.pendingPipelines,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:ne*Je,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*se,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:ae*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:ae*t.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubAsset=Se(o,s=>{this.requestAsset(s)&&(this.assetsChanged=!0,o.requestRender())}),this.unsubEvict=xe(s=>{if(this.nativeAssetIds.delete(s.id),s.kind==="texture")this.lutIds.delete(s.id),this.environment?.gpu.textureIds.delete(s.id);else if(s.kind==="renderTarget")this.outputs?.evict(s.id);else if(s.kind==="compute")this.computes?.evict(s.id),this.computeIds.delete(s.id);else if(s.kind==="buffer")this.countBufferIds.delete(s.id);else if(s.kind==="effect")this.effects?.evict(s.id),this.effectIds.delete(s.id);else if(s.kind==="mesh"){let f=this.meshBuffers.get(s.id);f&&(f.vertices.destroy(),f.attrs!==this.defaultAttrsBuffer&&f.attrs.destroy(),f.indices.destroy(),f.skin?.destroy(),this.meshBuffers.delete(s.id))}else if(s.kind==="material"){let f=this.materialGpus.get(s.id);f&&(f.uniform.destroy(),this.materialGpus.delete(s.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,t){this.loads++,Promise.resolve(e).then(()=>{this.disposed||ie(t)},i=>{this.disposed||this.onError(Pt(i))}).finally(()=>this.loads--)}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;loadingPost;ocean;loadingOcean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;effects;computes;cameraMaterials;instanceLevels;loadingLevels;lightProbes;occlusion;loadingLightProbes;loadingCameraMaterials;loadingComputes;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;ssr;loadingSsr;effectIds=new Set;computeIds=new Set;countBufferIds=new Set;size=[0,0];msaaCount;nativeAssetIds=new Set([k]);assetsChanged=!1;lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;unsubAsset;quality;laterComponents;unusedComponents;static async requestDevice(){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let e=await we(navigator.gpu);if(!e)throw new Error("No WebGPU adapter is available");return e}static async create(e,t,i){let a=navigator.gpu.getPreferredCanvasFormat(),o=Ne(i),n=e.count(F)>0||e.count(Me)>0||e.count(Re)>0;if(n)for(let f of e.query(F)){let p=f.get(F);if(p.clear==="color"&&p.clearColor.w<1){n=!1;break}}let d=We(t,n),s=new r(t,o,a,d,e);s.deviceCache.renderers.add(s);try{e.forEachReferencedAsset(c=>s.requestAsset(c)),s.reflectionsEnabled=e.count(Ce)>0;for(let c of e.query(re)){let{lut:u}=c.get(re);u&&s.lutIds.add(u)}let f=Array.from(s.nativeAssetIds).some(c=>z(c)?.kind==="material"&&he(c)?.value.tonemapped===!1),p=Promise.all([(e.count(A)||e.count(_)||e.count(H))&&s.loadEnvironment(),e.count(X)&&s.loadLightProbes(),e.count(Le)&&s.loadAreaLights(),e.count(me)&&s.loadSsr()]);s.loadingPost=Ve.create(t,a,d).then(c=>{if(s.disposed)return c.dispose();s.post=c});let l=o.antialias==="taa"?s.loadTemporal():e.count(Be)&&s.loadLens("motionBlur");return await Promise.all([s.loadingPost,s.needsOutputs&&s.loadOutputs(),s.effectIds.size&&s.loadEffects(),(s.computeIds.size||s.countBufferIds.size)&&s.loadComputes(),e.count(ke)&&s.loadLens("depthOfField"),p.then(()=>s.prepareCorePipelines()),Promise.all([p,l]).then(()=>s.prepareMaterials()),f&&s.loadDisplayLayer(),s.lutIds.size&&s.loadTextures(),e.count(Ge)&&s.loadDepthOverlay("ao"),e.count(ze)&&s.loadDepthOverlay("volumetricFog")]),s}catch(f){throw s.dispose(),f}}shadowEntries(){return ge()}pipelineLayout(e){let t=e.map(T).join(":"),i=this.deviceCache.pipelineLayouts.get(t);return i||(i=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(t,i)),i}createLiquidBindings(e){let t=`${e?1:0}:${this.msaaCount>1?1:0}`,i=this.deviceCache.liquidBindings.get(t);if(i)return i;let a=GPUShaderStage.FRAGMENT,o=GPUShaderStage.VERTEX|a,n=[{binding:0,visibility:a,texture:{sampleType:"float"}},{binding:1,visibility:a,sampler:{type:"filtering"}},{binding:2,visibility:a,texture:{sampleType:"float"}},{binding:3,visibility:a,texture:{sampleType:"depth",multisampled:this.msaaCount>1}}];return e&&n.push({binding:4,visibility:o,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:a,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:o,sampler:{type:"filtering"}}),i=this.device.createBindGroupLayout({entries:n}),this.deviceCache.liquidBindings.set(t,i),i}createBatchLayout(e,t){let i=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];return e.length&&i.push(...this.textures.materialLayoutEntries(e)),t&&i.push({binding:t.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:i})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:t,materialLayoutEntries:i}])=>{this.disposed||(this.textures={uploads:new e(this.device),materialTextures:t,materialLayoutEntries:i})})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}shaderSource(e){let t=this.deviceCache.shaderModules,i=t.get(e);return i||t.set(e,i={id:t.size}),i}shaderModule(e){let t=this.shaderSource(e),i=t.module?.deref();if(i)return i;let a=this.device.createShaderModule({code:globalThis.__peachStartWorldRenderer?e:Ye(e)});return t.module=new WeakRef(a),a}compilePipelineAsync(e,t){let i=this.pipelines.get(e);if(i)return Promise.resolve(i);let a=this.pendingPipelines.get(e);if(!a){let o=this.deviceCache.compiling,n=o.length>=8?o.shift():void 0,d=()=>this.device.createRenderPipelineAsync(t());a=(n?n.then(d,d):d()).then(s=>(this.pipelines.set(e,s),this.pendingPipelines.delete(e),s)).catch(s=>{throw this.pendingPipelines.delete(e),s}),o.push(a),this.pendingPipelines.set(e,a)}return a}createSkyPipeline(e,t,i){let a=i??this.shaderModule(q({},{reflect:e,environment:t?.shader}));return this.device.createRenderPipelineAsync({layout:t?this.pipelineLayout([this.sharedLayout,t.emptyLayout,t.layout]):this.deviceCache.clearLayout,vertex:{module:a,entryPoint:"skyVertex"},fragment:{module:a,entryPoint:"skyFragment",targets:[{format:this.sceneFormat}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){let e=()=>{let i=this.deviceCache.reflectionSky.get(this.sceneFormat);return i||(i=this.createSkyPipeline(!0).catch(a=>{throw this.deviceCache.reflectionSky.delete(this.sceneFormat),a}),this.deviceCache.reflectionSky.set(this.sceneFormat,i)),i},{environment:t}=this;return this.loadingReflectionSky??=Promise.all([t?t.reflectionSky??this.createSkyPipeline(!0,t.gpu):e(),this.world.nativeWorld?.(6,4)]).then(([i])=>{this.disposed||(t?t.reflectionSky=i:this.reflectionSky=i)}).catch(i=>{throw this.loadingReflectionSky=void 0,i})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let t=await e.create(this.device,this.shadowEntries(),this.laterComponents.includes(X),!this.unusedComponents.includes(_),!this.unusedComponents.includes(H),this.sceneFormat);if(this.disposed){t.neutral.destroy();return}for(let o of this.world.query(A))t.textureIds.add(o.get(A).texture);let[i,a]=await Promise.all([this.createSkyPipeline(!1,t),this.reflectionsEnabled?this.createSkyPipeline(!0,t):void 0,t.textureIds.size&&this.loadTextures(),this.reflectionsEnabled&&this.world.nativeWorld?.(6,4)]);this.disposed?t.neutral.destroy():this.environment={gpu:t,sky:i,reflectionSky:a}})}loadLevels(){return this.loadingLevels??=Promise.all([import("./instanceLevels.js"),this.world.nativeWorld?.(6,2)]).then(([{InstanceLevels:e}])=>{this.instanceLevels=new e(this.device)})}loadLightProbes(){return this.loadingLightProbes??=Promise.all([import("./lightProbesGpu.js"),this.loadEnvironment(),this.world.nativeWorld?.(6,1),j()]).then(async([{LightProbesGpu:e,materialProbesWGSL:t},,,i])=>{let a=this.deviceCache,o=await(a.lightProbes??=e.create(this.device,i).catch(n=>{throw a.lightProbes=void 0,n}));this.disposed||!this.environment||(this.environment.gpu.shader+=t,this.lightProbes=o)})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}loadSsr(){return this.loadingSsr??=Promise.all([import("./ssrGpu.js"),this.world.nativeWorld?.(6,4)]).then(async([{ssrGpu:e,ssrWGSL:t}])=>{let i=await e(this.device,this.msaaCount,this.sceneFormat);this.disposed?i.dispose():this.ssr={gpu:i,wgsl:t}})}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3|+!!this.lightProbes<<4|+!!this.ssr<<5}directionalShadows(e){let t=Array(4).fill(e(0));for(let i=1;i<Math.min(4,this.quality.maxCascades);i++)t[i]=e(i);return t}async prepareCorePipelines(){let e=this.deviceCache,t,i=()=>t??=this.shaderModule(q({})),a=this.directionalShadows(p=>this.compilePipelineAsync(`dir-shadow/${p}`,()=>N(i(),e.dirShadowLayout,p)));if(!e.coreBase){let p=i();e.coreBase=Promise.all([this.device.createRenderPipelineAsync(N(p,e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:p,entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule($e),entryPoint:"assign"}})]).then(([l,c,u])=>({atlasShadow:l,atlasClear:c,cluster:u})).catch(l=>{throw e.coreBase=void 0,l})}let o=`${this.msaaCount}:${this.sceneFormat}`,n=e.coreMsaa.get(o);if(!n){let p=i(),l=c=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:p,entryPoint:"depthClearVertex"},fragment:{module:p,entryPoint:"cameraClear",targets:[{format:this.sceneFormat,writeMask:c?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}});n=Promise.all([this.createSkyPipeline(!1,void 0,p),l(!1),l(!0)]).then(([c,u,h])=>({sky:c,clear:[u,h]})).catch(c=>{throw e.coreMsaa.delete(o),c}),e.coreMsaa.set(o,n)}let[d,s,f]=await Promise.all([e.coreBase,n,Promise.all(a),this.reflectionsEnabled&&this.loadReflectionSky()]);this.shadowPipelines=f,this.atlasShadowPipeline=d.atlasShadow,this.atlasClearPipeline=d.atlasClear,this.skyPipeline=this.environment?.sky??s.sky,this.clearPipelines=s.clear,this.clusterPipeline=d.cluster}currentMaterial(e){return!this.disposed&&this.nativeAssetIds.has(e.id)&&z(e.sourceId)?.version===e.version}ensureMaterialGpu(e,t){let{id:i,value:a}=e,o=this.materialGpus.get(i),n=o?.features===this.materialFeatures?o:void 0;if(n?.version===e.version&&(!t||n.skin))return n;if(a.liquid&&!a.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),i),t&&!n?.skin?void 0:n;if(Z(a)&&!this.textures)return this.load(this.loadTextures(),i),t&&!n?.skin?void 0:n;let d=this.materialFeatures,s=`${i}:${e.version}:${d}:${!!t}`;if(this.pendingMaterials.has(s))return t&&!n?.skin?void 0:n;let f=this.textures?.materialTextures(a),p=this.materialBatchLayout(f?.maps),l=t?this.materialBatchLayout(f?.maps,t):void 0,c=!0,u=S=>{let v=this.pipelines.get(S);return v||(c=!1),v},h=this.materialPipelines(a,f,p,u),y=t?this.materialPipelines(a,f,l,u,t):void 0,w=S=>{let[v,R,L,B,U,...M]=S;if(!v)return;let C=[];for(let G of M){if(!G)return;C.push(G)}return[v,R,L,B,U,...C]},x=c?w(h):void 0,m=c&&y?w(y):void 0;if(c&&x&&(!t||m)){let S=this.installMaterialGpu(e,x,p,f?.maps,o?.uniform);if(t&&m&&l){let[v,R,L,B,U,...M]=m;S.skin={scene:v,reflection:R,motion:L,display:B,survey:U,shadows:M,layout:l}}return S}let g=(S,v)=>this.compilePipelineAsync(S,v),b=Promise.all([Promise.all(this.materialPipelines(a,f,p,g)),t&&l?Promise.all(this.materialPipelines(a,f,l,g,t)):void 0]).then(([S,v])=>{if(!this.currentMaterial(e)||this.materialFeatures!==d)return;let R=this.installMaterialGpu(e,S,p,f?.maps,this.materialGpus.get(i)?.uniform);if(v&&l){let[L,B,U,M,C,...G]=v;R.skin={scene:L,reflection:B,motion:U,display:M,survey:C,shadows:G,layout:l}}}).finally(()=>{this.pendingMaterials.delete(s)});return this.pendingMaterials.set(s,b),this.load(b,i),t&&!n?.skin?void 0:n}oceanBindings(){return this.oceanSurface??=Oe(this.device,this.createLiquidBindings(!0)),this.oceanSurface.gpu}loadOcean(){return this.loadingOcean??=Promise.resolve().then(async()=>{if(this.disposed)return;let e=this.oceanBindings(),[{OceanWaves:t}]=await Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)]);if(this.disposed)return;let i=await t.create(this.device,e);this.disposed?i.dispose():this.ocean=i}).catch(e=>{throw this.loadingOcean=void 0,e})}async prepareMaterials(){let e=this.deviceCache.surfaces.collect(this.nativeAssetIds);await Promise.all([e.some(({asset:t})=>t.value.ocean)&&this.loadOcean(),...e.map(async({id:t,asset:i})=>{if(t!==i.id)return;Z(i.value)&&await this.loadTextures(),i.value.liquid&&!i.value.ocean&&await this.loadLiquidShade();let a=this.textures?.materialTextures(i.value),o=this.materialBatchLayout(a?.maps),n=await Promise.all(this.materialPipelines(i.value,a,o,(d,s)=>this.compilePipelineAsync(d,s)));this.currentMaterial(i)&&this.installMaterialGpu(i,n,o,a?.maps)})])}materialBatchLayout(e=[],t){if(!e.length&&!t)return;let i=[t?"skin":"",...e.map(o=>o.kind!=="buffer"&&o.slot?`${o.kind}+`:o.kind)].join("/"),a=this.texturedLayouts.get(i);return a||this.texturedLayouts.set(i,a=this.createBatchLayout(e,t)),a}materialPipelines(e,t,i,a,o){let n=[...Pe,...o?[o.skinVertexLayout]:[],...e.instances?.levels?[yt]:[]],d=this.environment?.gpu,s=e.cameraMaterial,f=!!(e.liquid||e.decal)||e.transmission>0,p=(e.alpha==="opaque"||e.alpha==="mask")&&!f,l=p&&!s&&!e.volume?this.lightProbes:void 0,c=p&&!s&&e.shading==="lit"?this.ssr:void 0,u=(m,g=!1)=>q(e,{reflectionBound:!m&&f,reflect:m,multisampled:!m&&!s?.format&&this.msaaCount>1,maps:t,skin:o,liquidShade:this.liquidShade,environment:d?.shader,areaLight:this.areaLight,survey:!m&&!g?l?.survey:void 0,ssr:!m&&!g?c?.wgsl:void 0,display:g,pair:t?void 0:this.deviceCache.surfaces.get(e)?.pair}),h=u(!1),y=(m,g=!1,b=!1)=>{let S=m||g?u(m,g):h,v=!m&&!!e.decal,R=!m&&!g&&!b?c:void 0,L=b?l.pipelines.capture:!m&&f?e.ocean?this.oceanBindings().layout:this.liquidBindings:R?.gpu.layout,B=b?"r8uint":s?.format??(g?Qe:this.sceneFormat),U=m||s?.format||b?1:this.msaaCount,M=[e.alpha,e.shading,m,g,B,e.liquid,v,!!R,e.depthWrite,e.doubleSided,U,T(i??this.batchLayout),T(d?.layout??this.shadowLayout),L?T(L):0,this.shaderSource(S).id].join("/");return a(M,()=>{let C=i||L||d?this.pipelineLayout([this.sharedLayout,i??this.batchLayout,d?.layout??this.shadowLayout,...L?[L]:[]]):this.materialLayout,G=this.shaderModule(s?.code?.(S)??S);return{layout:C,vertex:{module:G,entryPoint:"vertexMain",buffers:n},fragment:{module:G,entryPoint:b?e.shading==="lit"?"captureLit":"captureUnlit":e.shading==="lit"?"litMain":"unlitMain",targets:[{format:B,blend:s?.format||b?void 0:vt(e.alpha)}]},primitive:{topology:"triangle-list",cullMode:b?"none":v?"front":e.doubleSided?"none":"back",frontFace:m?"cw":"ccw"},depthStencil:b?void 0:{format:"depth32float",depthWriteEnabled:v?!1:e.depthWrite,depthCompare:v?"greater-equal":"less"},multisample:{count:U}}})},w=this.effects?.postPipelines.motion,x;if(w&&p&&e.depthWrite&&!s){let m=q(e,{pass:"motion",maps:t,skin:o});x=a(`motion/${e.doubleSided}/${this.msaaCount}/${T(i??this.batchLayout)}/${this.shaderSource(m).id}`,()=>w.material(m,this.sharedLayout,i??this.batchLayout,n,e.doubleSided,this.msaaCount))}return[y(!1),this.reflectionsEnabled&&p&&!s?y(!0):void 0,x,e.tonemapped||s?void 0:y(!1,!0),l?y(!1,!1,!0):void 0,...!s&&(e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||o))?this.materialShadows(e,t,i,a,n,o):[]]}materialShadows(e,t,i,a,o,n){let d=q(e,{pass:"shadow",maps:t,skin:n}),s,f=i??this.batchLayout,p=i?this.pipelineLayout([this.sharedLayout,f]):this.deviceCache.dirShadowLayout,l=i?this.pipelineLayout([this.sharedLayout,f,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,c=T(f),u=h=>a(`shadow/${e.alpha}/${h}/${c}/${this.shaderSource(d).id}`,()=>N(s??=this.shaderModule(d),h===4?l:p,h,e.alpha==="mask",o));return[...this.directionalShadows(u),u(4)]}installMaterialGpu(e,[t,i,a,o,n,...d],s,f,p=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})){let l=e.value;this.writeMaterialUniform(p,l);let c={version:e.version,features:this.materialFeatures,uniform:p,scenePipeline:t,reflectionPipeline:i,motion:a,displayPipeline:o,survey:n,shadowVariants:d,layout:s,maps:f,alpha:l.alpha,liquid:!!l.liquid||l.transmission>0||!!l.decal,ocean:!!l.ocean,sort:l.sort};return this.materialGpus.set(e.id,c),c}writeMaterialUniform(e,t){let i=new Float32Array(28);i[0]=t.color[0],i[1]=t.color[1],i[2]=t.color[2],i[3]=t.color[3],i[4]=t.emissive[0],i[5]=t.emissive[1],i[6]=t.emissive[2],i[7]=t.alphaCutoff,i[8]=t.roughness,i[9]=t.metalness,i[10]=this.deviceCache.surfaces.get(t)?.index??0,i[11]=t.alpha==="multiply"?1:0,i[12]=t.normalScale??1,i[13]=t.gltf?.strength??1,i[14]=t.clearcoatRoughness,i[15]=t.detailScale??8,i[16]=t.transmission,i[17]=t.ior,i[18]=t.thickness,i[19]=t.clearcoat,i[20]=t.attenuationColor[0],i[21]=t.attenuationColor[1],i[22]=t.attenuationColor[2],i[23]=Number.isFinite(t.attenuationDistance)?t.attenuationDistance:0,i[24]=((t.ior-1)/(t.ior+1))**2*t.specular,i[25]=t.environmentIntensity,i[26]=t.specular,i[27]=t.detailStrength??.35,this.device.queue.writeBuffer(e,0,i)}ensureMeshGpu(e){if(!z(e))return;let i=Ue.resolve(e);if(!i)return;let a=i.value,o=this.meshBuffers.get(i.id),n=o?.version===i.record.version?o:void 0,d=a.skin&&Ae.animated?.has(this.world);if(n&&(!d||n.skin))return n;d&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(x=>{this.disposed||(this.skinGpu=x)}),this.load(this.loadingSkinGpu,k));let s=d&&a.skin?this.skinGpu?.skinBuffer(this.device,a.skin,a.vertices.length/9):void 0;if(n)return n.skin=s,te(i.id,i.record.gpu+(s?.size??0)),n;let f=this.device.createBuffer({size:Math.max(36,a.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(f,0,a.vertices);let p=this.world.nativeWorld?.index16?gt(a.indices):a.indices,l=this.device.createBuffer({size:Math.max(4,p.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(l,0,p);let c=_e(a),u=this.defaultAttrsBuffer,h=0;c&&(u=this.device.createBuffer({size:Math.max(J,c.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(u,0,c),h=c.byteLength);let y=a.vertices.byteLength+l.size+h+(s?.size??0),w={vertices:f,attrs:u,indices:l,index16:p.BYTES_PER_ELEMENT===2,count:a.indices.length,radius:a.radius,skin:s,version:i.record.version};return this.meshBuffers.set(i.id,w),te(i.id,y),w}requestAsset(e){if(this.nativeAssetIds.has(e))return!1;let t=z(e)?.kind;return t==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.loadingPost&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):t==="compute"?this.computeIds.has(e)?!1:(this.computeIds.add(e),this.loadingPost&&!this.loadingComputes?this.load(this.loadComputes(),e):this.loadingPost&&!this.textures&&this.computes?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):t==="buffer"?this.countBufferIds.has(e)?!1:(this.countBufferIds.add(e),this.loadingPost&&!this.loadingComputes&&this.load(this.loadComputes(),e),!0):t!=="mesh"&&t!=="material"&&t!=="renderTarget"?!1:(this.nativeAssetIds.add(e),t==="renderTarget"&&(this.needsOutputs=!0,this.loadingPost&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadComputes(){return this.loadingComputes??=Promise.all([import("./computeGpu.js"),j(),this.world.nativeWorld?.(6,2)]).then(async([{ComputeGpu:e},t])=>{if(this.disposed)return;let i=new e(this.device,this.msaaCount>1,this.world,t);this.computes=i,!this.textures&&i.needsTextures(this.computeIds)&&await this.loadTextures()})}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount,this.world))})}loadCameraMaterials(){return this.loadingCameraMaterials??=Promise.all([import("./cameraMaterial.js"),this.world.nativeWorld?.(6,1)]).then(([{CameraMaterials:e}])=>{this.cameraMaterials=new e})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:t})=>t(this.device,this.msaaCount,this.sceneFormat)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:t})=>t(this.device,this.msaaCount,q({}),this.sharedLayout,this.shadowLayout,this.sceneFormat))]).then(([,t])=>{this.disposed?t.uniform.destroy():this.depthOverlays[e]=t})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),j(),this.world.nativeWorld?.(6,1),this.loadingPost]).then(async([{EffectGpu:e},t])=>{if(this.disposed)return;let i=await e.create(this.device,this.post,this.outputFormat,this.msaaCount>1,t);this.disposed||(this.effects=i,await Promise.all([i.prepare(this.effectIds),i.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let t=this.effects;!t||this.disposed||(e==="depthOfField"?await t.loadDepthOfField():t.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:i})=>i(this.device,t,this.quality)))})}async loadTemporal(){let[{temporalGpu:e}]=await Promise.all([import("./temporalGpu.js"),this.loadLens("motionBlur")]),t=this.effects,i=t?.postPipelines.motion;i&&(t.postPipelines.temporal=await e(this.device,t,i.input,this.outputFormat))}requestNativeAssets(e){if(!e?.length)return this.assetsChanged;let t=this.assetsChanged;for(let i of e)if(i===0&&this.oceanSurface)this.loadingOcean||this.load(this.loadOcean(),k);else if(i===1||i===4){let a=i===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(a),k)}else if(i===2)this.load(this.loadEnvironment(),k);else if(i===3)this.load(this.loadAreaLights(),k);else if(i===5||i===6){let a=i===5?"depthOfField":"motionBlur";this.load(this.loadLens(a),k)}else if(i===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),k);else if(i===8)this.load(this.loadCameraMaterials(),k);else if(i===9)this.lightProbes||this.load(this.loadLightProbes(),k);else if(i===10&&!this.occlusion)this.load(Promise.all([import("./occlusionGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{occlusionGpu:a}])=>a(this.device,this.msaaCount>1)).then(a=>{this.occlusion=a}),k);else if(i===11&&!this.ssr)this.load(this.loadSsr(),k);else if(z(i)?.kind==="texture"){let a=this.environment?.gpu;if(a){for(let o of this.world.query(A))if(o.get(A).texture===i){a.textureIds.has(i)||(a.textureIds.add(i),this.textures||this.load(this.loadTextures(),i),t=!0);break}if(a.textureIds.has(i))continue}if(this.lutIds.has(i))continue;this.lutIds.add(i),this.textures||this.load(this.loadTextures(),i),t=!0}else this.requestAsset(i)&&(t=!0);return t}nativeAssets(){this.assetsChanged=!1;let e=[];for(let l of this.nativeAssetIds){if(z(l)?.kind!=="mesh")continue;let c=this.ensureMeshGpu(l);c&&e.push({id:l,vertices:c.vertices,attrs:c.attrs,indices:c.indices,index16:c.index16,count:c.count,radius:c.radius,lods:Te(l),skin:c.skin})}let t=[],i=this.cameraMaterials?.variants;if(i)for(let l of i.values())this.nativeAssetIds.delete(l);let a=this.cameraMaterials?.assets(this.world,this.nativeAssetIds);fe(i,this.nativeAssetIds);let o=this.textures?.uploads,n=e.some(l=>l.skin)?this.skinGpu:void 0;for(let{id:l,asset:c}of this.deviceCache.surfaces.collect(this.nativeAssetIds)){let u=this.ensureMaterialGpu(c,n);if(!u)continue;let h=c.value,y=(u.alpha==="opaque"||u.alpha==="mask")&&!u.liquid,w=o&&u.maps?.map(g=>o.bind(g,b=>this.requestAsset(b)));if(w?.includes(void 0))continue;let x;if(h.instances?.levels&&!h.cameraMaterial&&(x=this.instanceLevels?.get(h.instances.place,this.textures?.materialTextures(h),g=>this.load(g,l)),!x)){!this.instanceLevels&&!this.loadingLevels&&this.load(this.loadLevels(),l);continue}let m={id:l,opaque:y,liquid:u.liquid,ocean:u.ocean,ssr:!!(y&&h.shading==="lit"&&!h.cameraMaterial&&this.ssr),depthWrite:h.depthWrite,shadows:y&&!h.cameraMaterial,displaced:!!h.vertex,defaultMaterial:l===k,sort:u.sort,scene:u.scenePipeline,reflection:u.reflectionPipeline,motion:u.motion,display:u.displayPipeline,survey:u.survey,shadowVariants:u.shadowVariants,skin:n&&u.skin,uniform:u.uniform,layout:u.layout,maps:w,levels:x};t.push(m)}e.sort((l,c)=>l.id-c.id);let d=l=>l.opaque?0:l.liquid?1:2;t.sort((l,c)=>d(l)-d(c)||l.sort-c.sort||l.id-c.id);let s=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},f=[];if(o)for(let l of this.lutIds){let{view:c,sampler:u}=o.get({id:l,kind:"3d",srgb:!1});z(l)?.state==="ready"&&f.push({id:l,group:this.post.lutGroup(c,u)})}let p=this.effects?.assets(this.effectIds,o,l=>this.requestAsset(l),(l,c)=>this.load(l,c));return t.some(l=>l.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),k),{meshes:e,materials:t,skinned:!!n,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:s,luts:f,...this.depthOverlays,effects:p,computes:this.computes?.assets(this.computeIds,this.countBufferIds,o,l=>this.outputs?.view(l),(l,c)=>this.load(l,c)),cameraMaterials:a?.length?a:void 0,effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,occlusion:this.occlusion,ssr:this.ssr?.gpu,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(o),rayLighting:this.lightProbes?.pipelines,sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,t=this.quality.antialias==="taa"?this.sceneFormat:this.outputFormat,i=e.displayLayers.get(t);if(!i){let a=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),o={srcFactor:"one",dstFactor:"one-minus-src-alpha"};i=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:a,entryPoint:"cover"},fragment:{module:a,entryPoint:"over",targets:[{format:t,blend:{color:o,alpha:o}}]}}).catch(n=>{throw e.displayLayers.delete(t),n}),e.displayLayers.set(t,i)}return Promise.all([i,this.world.nativeWorld?.(6,4)]).then(([a])=>{this.disposed||(this.displayLayer=a)}).catch(a=>{throw this.loadingDisplayLayer=void 0,a})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:se,maxBatches:this.maxBatches,frameStride:ne,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,sunShadow16:!0,hdr11:this.sceneFormat==="rg11b10ufloat",...this.nativeAssets()}}nativeTargets(e,t){return(!this.backing||this.size[0]!==e||this.size[1]!==t)&&(this.backing=this.post.createTargets(e,t,this.msaaCount),this.size=[e,t],this.computes&&this.outputs&&ie(k)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}publishTargets(e,t,i,a){let o=this.backing;e(0,t,i,this.nativeTargets(...a)),o!==this.backing&&o?.dispose(),this.computes||this.outputs?.releaseRetired()}publishAssets(e){e(6,this.nativeAssets()),this.outputs?.releaseRetired()}dispose(){this.disposed=!0,this.deviceCache.renderers.delete(this),this.unsubEvict(),this.unsubAsset(),fe(this.cameraMaterials?.variants),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())e.vertices.destroy(),e.attrs!==this.defaultAttrsBuffer&&e.attrs.destroy(),e.indices.destroy(),e.skin?.destroy();for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.ssr?.gpu.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{pe as Renderer,K as SurfaceSlots,Pt as asError};
