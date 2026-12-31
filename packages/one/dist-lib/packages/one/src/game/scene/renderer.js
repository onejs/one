import Q from"typegpu";import*as z from"typegpu/data";import{compilePipelinesInWorkers as It,pipelinesInFlight as Tt}from"../../platform/compilePipelinesInWorkers.js";import{gpuDevice as qt}from"../../platform/gpuDevice.js";import{isWebKit as dt}from"../../platform/webkit.js";import{markUploaded as Ne,onAssetEvict as ft,recordOf as j,release as Ft,touchAsset as je}from"../assets.js";import{watchAssetReferences as At}from"../world.js";import{AmbientOcclusion as Et,AreaLight as Ot,Camera as Le,Cascades as He,ColorGrade as _e,DepthOfField as Dt,DirectionalLight as Xe,meshStore as Vt,MotionBlur as Wt,OrthographicCamera as Nt,PerspectiveCamera as jt,PlanarReflection as Ht,PointLight as Ke,renderMaterial as pt,ScreenSpaceReflections as oe,Shadow as ne,ShadowBounds as _t,SpotLight as Ye,standard as I,VolumetricFog as Xt,meshLods as Kt}from"./components.js";import{Compute as Yt}from"./compute.js";import{Atmosphere as Ce,LightProbes as le,ReflectionProbe as Re,Skybox as Y}from"./environment.js";import{fogWGSL as Zt}from"./fog.js";import{sceneHooks as Qt}from"./input.js";import{CLUSTER_COUNT as Ze,CLUSTER_X as pe,CLUSTER_Y as Ge,CLUSTER_Z as Jt,clusterShader as er}from"./lighting.js";import{lightingWGSL as ue}from"./lightingWGSL.js";import{createOceanSurface as tr,spectralSurface as rr}from"./oceanSurface.js";import{maxHdr as ir,PostStack as sr,resolveHdrFormat as ar}from"./post.js";import{resolveQuality as nr}from"./quality.js";import{attributeStride as ye,LightInput as or,packVertexAttributes as lr,Surface as ze,SurfaceInput as ht,VertexInput as cr,VertexOutput as ur}from"./surface.js";import{textureStore as dr}from"./texture.js";import{unrollLoops as fr}from"./unrollLoops.js";import{billboardBit as pr,entityIndexMask as hr}from"./visibility.js";var mr="rgba8unorm",Qe=256,Je=1024,vr=64,he=268435456,gr=536870912,yr=196,Me=[Yt,le,oe],wr=[Ce,Re,Y],br=(t,e,r,i)=>{let s=i==="motion",n=i==="shadow"&&t.alpha!=="mask",o=!!(i&&(s||n)&&!t.vertex&&!t.particles&&!r),a=i==="shadow"||!i&&!t.shading,l=!i&&!t.shading;return`
${ue.structs}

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
${l?"@fragment fn cameraClear() -> @location(0) vec4f { return frame.clearColor; }":""}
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
  ${o?"":`@location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,`}
  ${r?.skinInputs??""}
  ${t.instances?.levels?"@location(9) slot: u32,":""}
}
${e?`var<private> particle: ${e};`:""}

${s&&o?`struct VertexOut {
  clip: vec4f,
  world: vec3f,
  entityFlags: u32,
}`:`struct VertexOut {
  @builtin(position) clip: vec4f,
  @location(0) world: vec3f,
  @location(1) normal: vec3f,
  @location(2) color: vec4f,
  @location(3) emissive: f32,
  ${t.decal?`@location(4) @interpolate(flat) local: vec3f,
  @location(5) @interpolate(flat) decalRow0: vec3f,
  @location(6) @interpolate(flat) decalRow1: vec3f,
  @location(7) @interpolate(flat) decalRow2: vec3f,`:`@location(4) local: vec3f,
  ${t.volume?"@location(5) @interpolate(flat) localEye: vec3f,":""}
  ${t.ocean?`@location(6) oceanDomain: vec2f,
  @location(7) @interpolate(flat) seaLevel: f32,`:""}`}
  @location(8) uv: vec2f,
  @location(9) custom: vec4f,
  @location(10) @interpolate(flat) instanceCustom: vec4f,
  @location(11) @interpolate(flat) entityFlags: u32,
  @location(12) uv1: vec2f,
}`}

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
  let e = entry & ${hr}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${pr}u) != 0u) {
    let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
    let up = normalize(vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y));
    let facing = mat3x3f(right, up, cross(right, up));
    out.world = facing * (position * s) + p;
    ${o?"":"out.normal = normalize(facing * (normal / max(abs(s), vec3f(1e-5))));"}
    if (vertexHook || decalOutput) {
      out.local = position;
      out.transform = mat4x4f(vec4f(facing[0] * s.x, 0.0), vec4f(facing[1] * s.y, 0.0), vec4f(facing[2] * s.z, 0.0), vec4f(p, 1.0));
    }
    if (volumeOutput) { out.localEye = (transpose(facing) * (eyePosition() - p)) / s; }
    return out;
  }
  let q = vec4At(capacity * 3u, e);
  out.world = rotate(q, position * s) + p;
  ${o?"":"out.normal = normalize(rotate(q, normal / max(abs(s), vec3f(1e-5))));"}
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

${r?.skinShader??""}

${i==="shadow"?"":s&&o?`fn geometryVertex(in: VertexIn, instance: u32) -> VertexOut {
  let placed = placeVertex(in, instance);
  let world = spectralDisplace(placed.world);
  return VertexOut(frame.viewProj * vec4f(world, 1.0), world, placed.flags);
}`:`${s?"fn geometryVertex(in: VertexIn, instance: u32)":"@vertex fn vertexMain(in: VertexIn, @builtin(instance_index) instance: u32)"} -> VertexOut {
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
  ${t.decal?`let da = placed.transform[0].xyz;
  let db = placed.transform[1].xyz;
  let dc = placed.transform[2].xyz;
  let det = dot(da, cross(db, dc));
  let invDet = select(1.0 / det, 0.0, abs(det) < 1e-12);
  out.decalRow0 = cross(db, dc) * invDet;
  // carry the projector origin until projectDecal reconstructs the local hit.
  out.local = placed.transform[3].xyz;
  out.decalRow1 = cross(dc, da) * invDet;
  out.decalRow2 = cross(da, db) * invDet;`:`out.local = in.position;
  ${t.volume?"out.localEye = placed.localEye;":""}
  ${t.ocean?`out.oceanDomain = placed.world.xz;
  out.seaLevel = placed.world.y;`:""}`}
  out.uv = in.uv;
  out.uv1 = in.uv1;
  out.custom = vertex.custom;
  out.instanceCustom = custom;
  out.entityFlags = placed.flags;
  return out;
}`}

fn instanceCustom(entity: u32) -> vec4f {
  if (generatedBatch) { return vec4f(0.0); }
  let c = u32(frame.renderParams.y) * 5u + entity * 4u;
  return vec4f(tint[c], tint[c + 1u], tint[c + 2u], tint[c + 3u]);
}

${a?n?`override shadowLayer: u32 = 0u;

fn shadowClip(clip: vec4f, skip: bool) -> vec4f {
  let dropped = skip${e?" || particle.positionSize.w <= 0.0":""};
  return select(clip, vec4f(2.0, 2.0, 2.0, 1.0), dropped);
}

@vertex fn shadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
  let placed = placeVertex(in, instance);
  let clip = frame.cascadeMats[shadowLayer] * vec4f(shadowPosition(in, placed), 1.0);
  return shadowClip(clip, (placed.flags & ${he}u) != 0u);
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${he}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowClip(clip, skip);
}`:`override shadowLayer: u32 = 0u;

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
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${he}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${he}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), skip));
}`:""}
`},ve=`let view = normalize(eyePosition() - in.world);
  let screen = (in.clip.xy - frame.viewportOrigin.xy) / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, n, view, screen);`;function Pr(t,e){let r=t==="r32uint"?"vec4u":"vec4f";return`
@fragment fn ${e?"litMain":"unlitMain"}(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) ${r} {
  let n = normalize(in.normal)${e?" * select(-1.0, 1.0, front)":""};
  ${ve}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  return ${r}(surf.color);
}
`}var xr=(t,e,r,i,s=!0,n=!0,o=!1,a=!1,l=!1,f=!1,g=!0,v=!0,d=!1,u=7,c=4)=>{let p=s?"discard; return vec4f(0.0);":"discard;";if(t.alpha==="multiply"&&t.shading==="lit"&&!t.liquid&&!t.ocean&&!(t.transmission??0))return`
@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${t.decal?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`:`let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`}
  ${ve}
  ${t.decal?`if (!decalHit.valid || surf.color.a <= 0.001) { ${p} }`:""}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${p} }
  return vec4f(surf.color.rgb * surf.color.a, surf.color.a);
}
`;let w=!!e?.includes("fn environmentSky("),m=e??"";!n&&m.includes("let hasMirror = mirror.w > 0.0;")&&(m=m.replace("let hasMirror = mirror.w > 0.0;","let hasMirror = false;")),!v&&m.includes("if (volumes > 1u && covered < 1.0)")&&(m=m.replaceAll("if (volumes > 1u && covered < 1.0)","if (false && covered < 1.0)"));let h=t.light?Wr(t.light):void 0,b=t.light?h?.minFacing?`if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) ${h.minFacing.op} ${h.minFacing.value} && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }`:"if (dl.dirIlluminance.w <= 0.0) { continue; }":"if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }",P=t.light&&!h?.usesShadow?"i == 0u && receivesShadow && coat > 0.0":"i == 0u && receivesShadow",y=t.light&&!h?.usesShadow?"shadowSlot > 0u && receivesShadow && coat > 0.0":"shadowSlot > 0u && receivesShadow",x=t.light?h?.minFacing?h.minFacing.value===0?`if (dot(sn, toL) ${h.minFacing.op} 0.0 && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }`:`let ndlRaw = dot(sn, toL);
      if (ndlRaw <= 0.0 && ndlRaw * ndlRaw ${h.minFacing.op==="<"?">":">="} ${h.minFacing.value*h.minFacing.value} * max(distSq, 1e-4) && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }`:"":"if (dot(sn, toL) <= 0.0 && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }",k=t.light?h?.shadowZero?`if (shadow > 0.0) {
      radiance += userLight(LightInput(albedo, sn, view, l, color, shadow, roughness, metalness, in.world));
      if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, color * shadow); }
    }`:`radiance += userLight(LightInput(albedo, sn, view, l, color, shadow, roughness, metalness, in.world));
    if (coat > 0.0 && shadow > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, color * shadow); }`:`if (shadow > 0.0) {
      let lux = color * shadow;
      radiance += evalBrdf(brdfView, sn, view, l, lux);
      if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, lux); }
    }`;return`
${m}
${r??""}
${i??""}
${r?`fn shadeLight(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, color: vec3f, shadow: f32, roughness: f32, metalness: f32, world: vec3f) -> vec3f {
  ${t.light?"return userLight(LightInput(albedo, n, v, l, color, shadow, roughness, metalness, world));":o?`let ndv = max(dot(n, v), 0.0);
  let a = roughness * roughness;
  let bv = makeBrdfView(albedo, matUniform.response.x, matUniform.response.z, ndv, a * a, envBrdf(ndv, roughness));
  return evalBrdf(bv, n, v, l, color * shadow);`:`let ndv = max(dot(n, v), 0.0);
  let a = roughness * roughness;
  let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
  let f90 = mix(matUniform.response.z, 1.0, metalness);
  let bv = makeBrdfView(albedo, f0, f90, ndv, a * a, metalness, envBrdf(ndv, roughness));
  return evalBrdf(bv, n, v, l, color * shadow);`}
}`:""}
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
  ${w?`
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    var behind = vec3f(0.0);
    if (environment.skybox.w < 1.0) { behind = skyColor(skyWeight(d.y)); }
    return environmentSky(d, behind, spread);
  }
  `:""}
  return skyColor(skyWeightCone(d.y, spread));
}

fn filteredSkyDiffuse(d: vec3f) -> vec3f {
  ${w?`
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    var behind = vec3f(0.0);
    if (environment.skybox.w < 1.0) { behind = skyColor(skyWeight(d.y)); }
    return environmentSky(d, behind, 1.3);
  }
  `:""}
  return skyColor(skyWeightDiffuse(d.y));
}

fn envLight(d: vec3f, spread: f32, world: vec3f) -> vec3f {
  ${e?`
  let probe = probeLight(world, d, spread);
  if (probe.a >= 1.0) { return probe.rgb * frame.displayParams.x; }
  return mix(filteredSky(d, spread), probe.rgb, probe.a) * frame.displayParams.x;
  `:"return filteredSky(d, spread) * frame.displayParams.x;"}
}

fn envLightDiffuse(d: vec3f, world: vec3f) -> vec3f {
  ${e?`
  let probe = probeLight(world, d, 1.3);
  if (probe.a >= 1.0) { return probe.rgb * frame.displayParams.x; }
  return mix(filteredSkyDiffuse(d), probe.rgb, probe.a) * frame.displayParams.x;
  `:"return filteredSkyDiffuse(d) * frame.displayParams.x;"}
}

// a screen hit already contains scene radiance. sky intensity only scales misses.
fn reflectionFromHit(in: VertexOut, ray: vec3f, roughness: f32, reflected: vec4f, hit: vec4f) -> vec3f {
  if (hit.a >= 1.0) { return hit.rgb; }
  ${n?`let local = reflected * (1.0 - smoothstep(0.24, 0.62, roughness));
  var light = local.rgb;
  let gain = (1.0 - local.a) * frame.displayParams.z;`:`var light = vec3f(0.0);
  let gain = frame.displayParams.z;`}
  if (gain > 0.0) {
    light += ${l?"envLightDiffuse(ray, in.world)":"envLight(ray, min(1.3, roughness * roughness * 1.6), in.world)"} * gain;
  }
  return mix(light, hit.rgb, hit.a);
}

fn reflectionLight(in: VertexOut, ray: vec3f, n: vec3f, view: vec3f, roughness: f32, reflected: vec4f) -> vec3f {
  let hit = ${i?"traceSsr(in.world, ray, n, view, roughness, in.clip.xy)":"vec4f(0.0)"};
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
  f0: ${o?"f32":"vec3f"},
  df: ${o?"f32":"vec3f"},
  ${f?"":"a2: f32,"}
  ndv: f32,
  ${f?"":"gvRoot: f32,"}
  a2Scale: ${o?"f32":"vec3f"},
  diffBase: vec3f,
}

${o?`fn makeBrdfView(albedo: vec3f, f0: f32, f90: f32, ndvRaw: f32, a2In: f32, ab: vec2f) -> BrdfView {
  let ndv = max(ndvRaw, 0.001);
  ${f?"":`let a2 = max(a2In, 1e-5);
  let gvRoot = sqrt(ndv * ndv * (1.0 - a2) + a2);`}
  let energyComp = 1.0 + f0 * (1.0 / max(ab.x + ab.y, 0.05) - 1.0);
  let diffBase = albedo * (1.0 / PI);
  return BrdfView(f0, f90 - f0, ${f?"":"a2, "}ndv, ${f?"":"gvRoot, "}${f?"(0.5 / PI) * energyComp":"a2 * (0.5 / PI) * energyComp"}, diffBase);
}

fn evalBrdf(bv: BrdfView, n: vec3f, v: vec3f, l: vec3f, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let h = normalize(v + l);
  let hdv = max(dot(h, v), 0.0);
  let u = clamp(1.0 - hdv, 0.0, 1.0);
  let u2 = u * u;
  let f = bv.f0 + bv.df * (u2 * u2 * u);
  ${f?"let spec = (bv.a2Scale * f) / max(ndl + bv.ndv, 1e-5);":`let ndh = max(dot(n, h), 0.0);
  let denom = ndh * ndh * (bv.a2 - 1.0) + 1.0;
  let gV = ndl * bv.gvRoot;
  let gL = bv.ndv * sqrt(ndl * ndl * (1.0 - bv.a2) + bv.a2);
  let spec = (bv.a2Scale * f) / (denom * denom * max(gV + gL, 1e-5));`}
  return (bv.diffBase * (1.0 - f) + vec3f(spec)) * (radiance * ndl);
}`:`fn makeBrdfView(albedo: vec3f, f0: vec3f, f90: f32, ndvRaw: f32, a2In: f32, metalness: f32, ab: vec2f) -> BrdfView {
  let ndv = max(ndvRaw, 0.001);
  ${f?"":`let a2 = max(a2In, 1e-5);
  let gvRoot = sqrt(ndv * ndv * (1.0 - a2) + a2);`}
  // Turquin multi-scattering energy compensation restores rough-surface microfacet bounces
  let energyComp = vec3f(1.0) + f0 * (1.0 / max(ab.x + ab.y, 0.05) - 1.0);
  let diffBase = albedo * ((1.0 - metalness) / PI);
  return BrdfView(f0, vec3f(f90) - f0, ${f?"":"a2, "}ndv, ${f?"":"gvRoot, "}${f?"(0.5 / PI) * energyComp":"a2 * (0.5 / PI) * energyComp"}, diffBase);
}

fn evalBrdf(bv: BrdfView, n: vec3f, v: vec3f, l: vec3f, radiance: vec3f) -> vec3f {
  let ndl = max(dot(n, l), 0.0);
  if (ndl <= 0.0) { return vec3f(0.0); }
  let h = normalize(v + l);
  let hdv = max(dot(h, v), 0.0);
  let u = clamp(1.0 - hdv, 0.0, 1.0);
  let u2 = u * u;
  let f = bv.f0 + bv.df * (u2 * u2 * u);
  ${f?"let spec = (bv.a2Scale * f) / max(ndl + bv.ndv, 1e-5);":`let ndh = max(dot(n, h), 0.0);
  let denom = ndh * ndh * (bv.a2 - 1.0) + 1.0;
  let gV = ndl * bv.gvRoot;
  let gL = bv.ndv * sqrt(ndl * ndl * (1.0 - bv.a2) + bv.a2);
  let spec = (bv.a2Scale * f) / (denom * denom * max(gV + gL, 1e-5));`}
  let diff = (vec3f(1.0) - f) * bv.diffBase;
  return (diff + spec) * radiance * ndl;
}`}

${ue.directionalShadows(u,c)}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vz = frame.view[0].z * world.x + frame.view[1].z * world.y + frame.view[2].z * world.z + frame.view[3].z;
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let cNear = min(max(near, 0.35), max(far * 0.25, near));
  let cFar = max(min(far, 96.0), cNear + 1.0);
  let depth = clamp(-vz, cNear, cFar);
  let zNorm = clamp((log2(depth) - log2(cNear)) / log2(cFar / cNear), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${Jt}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${pe})), ${pe-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${Ge})), ${Ge-1}u);
  return cx + cy * ${pe}u + cz * ${pe*Ge}u;
}

@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${t.decal?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`:`let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`}
  ${ve}
  let sn = normalize(surf.normal);
  ${f?"":`let du = dpdx(sn);
  let dv = dpdy(sn);
  let normalKernel = min(0.3 * (dot(du, du) + dot(dv, dv)), 0.2);`}
  ${t.decal?`if (!decalHit.valid || surf.color.a <= 0.001) { ${p} }`:""}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { ${p} }
  ${d?`if (surf.color.a <= 0.0) { ${p} }`:""}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${p} }
  ${t.alpha==="multiply"?"return vec4f(surf.color.rgb * surf.color.a, surf.color.a);":""}

  transmissionBase = surf.color.rgb;
  transmissionRoughness = surf.roughness;
  let albedo = surf.color.rgb * (1.0 - matUniform.layers.x);
  ${f?`let a2 = 1.0;
  let roughness = 1.0;`:`let r0 = clamp(surf.roughness, 0.04, 1.0);
  let a0 = r0 * r0;
  let a2 = clamp(a0 * a0 + normalKernel, 0.0, 1.0);
  let roughness = sqrt(sqrt(a2));`}
  let coat = ${t.clearcoat?"matUniform.layers.w":"0.0"};
  let coatRoughness = ${t.clearcoat?"filteredRoughness(clamp(matUniform.mapParams.z, 0.04, 1.0), normalKernel)":"1.0"};
  var coated = vec3f(0.0);
  let metalness = ${o?"0.0":"clamp(surf.metalness, 0.0, 1.0)"};
  let receivesShadow = (in.entityFlags & ${gr}u) == 0u;

  let reflDir = reflect(-view, sn);
  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * ${o?"":"(1.0 - metalness * 0.85) * "}hemiColor * (frame.ambient.w / PI)${a?"":" * surf.occlusion"};
  ${e?.includes("fn bouncedLight(")?n?`let glossy = roughness < 0.62 || (coat > 0.0 && coatRoughness < 0.62);
  let indirect = bouncedLight(in.world, sn, vec4f(reflDir, select(0.0, 1.0, glossy)));
  let reflected = indirect.glossy;
  let covered = indirect.coverage;
  let bounced = indirect.diffuse.rgb / PI;
  radiance *= 1.0 - indirect.diffuse.a;`:`let indirect = bouncedLightDiffuse(in.world, sn);
  let reflected = vec4f(0.0);
  let covered = indirect.coverage;
  let bounced = indirect.diffuse.rgb / PI;
  radiance *= 1.0 - indirect.diffuse.a;`:"let covered = 0.0; let reflected = vec4f(0.0); let bounced = vec3f(0.0);"}

  let ndv = max(dot(sn, view), 0.0);
  let ab = ${f?"vec2f(0.4524, -0.0024)":"envBrdf(ndv, roughness)"};
  ${o?`let f0 = matUniform.response.x;
  let f90 = matUniform.response.z;
  ${t.light?"":"let brdfView = makeBrdfView(albedo, f0, f90, ndv, a2, ab);"}`:`let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
  let f90 = mix(matUniform.response.z, 1.0, metalness);
  ${t.light?"":"let brdfView = makeBrdfView(albedo, f0, f90, ndv, a2, metalness, ab);"}`}

  if (frame.displayParams.y + frame.displayParams.z + covered${i?" + ssrFrame.params.x":""} > 0.0) {
    ${o?`let fssEss = f0 * ab.x + ab.y * f90;
    let ems = max(1.0 - (ab.x + ab.y), 0.0);
    let fAvg = f0 + (1.0 - f0) / 21.0;
    let fms = fssEss * fAvg / max(1.0 - fAvg * ems, 0.05);
    let fmsEms = fms * ems;
    let kD = albedo * max(1.0 - fssEss - fmsEms, 0.0);`:`let fssEss = f0 * ab.x + ab.y * f90;
    let ems = max(1.0 - (ab.x + ab.y), 0.0);
    let fAvg = f0 + (1.0 - f0) / 21.0;
    let fms = fssEss * fAvg / max(vec3f(1.0) - fAvg * ems, vec3f(0.05));
    let fmsEms = fms * ems;
    let kD = albedo * (1.0 - metalness) * max(vec3f(1.0) - fssEss - fmsEms, vec3f(0.0));`}
    let horizon = clamp(1.0 + dot(reflDir, n), 0.0, 1.0);
    let diffOcc = ${a?"matUniform.response.y":"surf.occlusion * matUniform.response.y"};
    let specOcc = ${a?"(horizon * horizon) * matUniform.response.y":"specularOcclusion(ndv, surf.occlusion, roughness) * (horizon * horizon) * matUniform.response.y"};
    var envDiff = bounced;
    let skyGain = (1.0 - covered) * frame.displayParams.y;
    if (skyGain > 0.0) { envDiff += envLightDiffuse(sn, in.world) * skyGain; }
    ${t.clearcoat&&i?`var envSpec: vec3f;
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
      let coatOcc = ${a?"matUniform.response.y":"specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y"};
      coated += coatSpec * coatOcc;
    }`:`let envSpec = reflectionLight(in, reflDir, sn, view, roughness, reflected);
    radiance += kD * envDiff * diffOcc + (fssEss * envSpec + fmsEms * envDiff) * specOcc;
    if (coat > 0.0) {
      let coatRefl = reflect(-view, n);
      let coatOcc = ${a?"matUniform.response.y":"specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y"};
      coated += reflectionLight(in, coatRefl, n, view, coatRoughness, reflected) * coatOcc;
    }`}
  }

  let dirCount = u32(frame.renderParams.z);
  for (var i = 0u; i < dirCount; i++) {
    let dl = frame.dirLights[i];
    let l = dl.dirIlluminance.xyz;
    ${b}
    var shadow = 1.0;
    if (${P}) {
      shadow = sampleDirectionalShadow(in.world, sn);
    }
    let color = dl.colorAngular.rgb * dl.dirIlluminance.w;
    ${k}
  }

  let localCount = u32(frame.renderParams.w);
  if (localCount > 0u) {
    let cid = clusterIndexFor(in.clip, in.world);
    let count = clusterCounts[cid];
    let base = cid * u32(frame.clusterParams.z);
    for (var k = 0u; k < count; k++) {
      let li = clusterIndices[base + k];
      ${r?`let light = lights[li];
      if (light.outerKindShadowLayers.y >= 2u) {
        radiance += rectangleLight(light, in.world, albedo, sn, view, roughness, metalness);
        continue;
      }
      let pr = light.posRange;
      let toL = pr.xyz - in.world;
      let distSq = dot(toL, toL);
      let rangeSq = pr.w * pr.w;
      if (distSq >= rangeSq) { continue; }
      ${x}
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
      let ci = light.colorIntensity;`:`let pr = lights[li].posRange;
      let toL = pr.xyz - in.world;
      let distSq = dot(toL, toL);
      let rangeSq = pr.w * pr.w;
      if (distSq >= rangeSq) { continue; }
      ${x}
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
      let ci = lights[li].colorIntensity;`}
      let r2 = safeSq / rangeSq;
      let win = max(1.0 - r2 * r2, 0.0);
      let atten = (win * win) / (distSq + 0.01);
      ${g?`var shadow = 1.0;
      let shadowSlot = ${r?"light":"lights[li]"}.outerKindShadowLayers.z;
      if (${y}) {
        let tileIdx = select(shadowSlot - 1u + cubeFaceIndex(-l), shadowSlot - 1u, kind == 1u);
        shadow = sampleAtlasShadow(tileIdx, in.world, sn);
      }`:"let shadow = 1.0;"}
      let color = ci.rgb * (ci.w / (4.0 * PI)) * atten * spot;
      ${k}
    }
  }

  if (coat > 0.0) {
    let fc = coat * fresnelSchlick(max(dot(n, view), 0.0), vec3f(0.04)).x;
    radiance = radiance * (1.0 - fc) + coated * fc;
  }
  radiance += surf.emissive * frame.displayParams.x + albedo * in.emissive * frame.displayParams.x;
  return blendColor(shade(radiance, surf.color.a, in, sn, view));
}
`},mt=`
${Zt}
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
`,Sr=(t,e=!0,r=!0,i=!1,s=!1,n=!1)=>{let o=r?"discard; return vec4f(0.0);":"discard;";return`
${mt}

fn finish(rgb: vec3f, world: vec3f) -> vec3f {
  let eye = eyePosition();
  let offset = world - eye;
  let amount = fogAmount(offset, eye, frame.fogColorNear.w, frame.fogParams, frame.camera.w);
  if (amount <= 0.0) { return rgb; }
  return mix(rgb, fogRadianceFor(normalize(offset)), amount);
}

${t?`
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
  let angleMask = smoothstep(${t.angleFade}, ${Math.min(t.angleFade+.25,.99)}, abs(dot(surfN, projUp)));
  let edgeBorder = ${Math.max(t.edgeFade,.001)};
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

${e?`@fragment fn unlitMain(inArg: VertexOut) -> @location(0) vec4f {
  ${t?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  let n = in.normal;`:i?`let in = inArg;
  let ray = normalize(in.local - in.localEye);
  let integrated = volumeScatter(in.color, in.local, ray, frame.camera.w);
  if (reflectionPass && in.world.y < frame.skyGround.w) { discard; }
  let scale = frame.displayParams.x;
  return blendColor(vec4f(integrated.rgb * scale, integrated.a * (1.0 - mist(in.world) * 0.72)));`:`let in = inArg;
  let n = normalize(in.normal);`}
  ${i?"":`${ve}
  ${t?`if (!decalHit.valid || surf.color.a <= 0.001) { ${o} }`:""}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { ${o} }
  ${s?`if (surf.color.a <= 0.0) { ${o} }`:""}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${o} }
  ${n?"return vec4f(surf.color.rgb * surf.color.a, surf.color.a);":`let scale = frame.displayParams.x;
  return blendColor(shade((surf.color.rgb * (1.0 + in.emissive) + surf.emissive) * scale, surf.color.a, in, surf.normal, view));`}`}
}`:""}
`},vt=`
@vertex fn depthClearVertex(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  return vec4f(p, 1.0, 1.0);
}
`,Lr=`
${ue.structs}
@group(0) @binding(0) var<uniform> frame: Frame;
${vt}
@fragment fn cameraClear() -> @location(0) vec4f { return frame.clearColor; }
`,gt=t=>`
${vt}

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
  return ${t?.includes("fn environmentSky(")?"environmentSky(ray, col, 0.0)":"col"} * skyScale;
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
`;function Gr(t,e){return`
${ue.structs}
@group(0) @binding(0) var<uniform> frame: Frame;
const reflectionPass: bool = ${t};
fn eyePosition() -> vec3f {
  var eye = frame.camera.xyz;
  if (reflectionPass) { eye.y = 2.0 * frame.skyGround.w - eye.y; }
  return eye;
}
${e??""}
${mt}
${gt(e)}
`}var Mr=`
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
`,kr=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,$r=t=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${t?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,Br=`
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
`,Ur=`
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
`,Cr=`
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
`,ke={volume:Q.fn([z.vec4f,z.vec3f,z.vec3f,z.f32],z.vec4f)`(c, p, r, t) { return c; }`,liquid:Q.fn([z.vec4f,z.vec3f,z.vec3f,z.vec3f,z.f32,z.f32],z.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:Q.fn([z.vec3f,z.f32],z.vec3f)`(w, t) { return vec3f(0.0); }`},yt=Q.fn([ht],ze)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:ze}),et=new Map,Rr=1,tt=new WeakMap;function V(t){let e=tt.get(t);return e===void 0&&(e=Rr++,tt.set(t,e)),e}var zr=()=>dt()?8:2,rt=new WeakMap;function we(t){if(!t)return"";let e=rt.get(t);return e===void 0&&(e=Q.resolve([t],{names:"random"}),rt.set(t,e)),e}var be=t=>t.replace(/\/\*[\s\S]*?\*\/|\/\/[^\n]*/g,""),wt=t=>/\b(?:dpdx|dpdy|fwidth)(?:Coarse|Fine)?\s*\(|\btextureSample(?:Bias|Compare)?\s*\(/.test(t),Ir=t=>t?wt(be(we(t))):!1;function bt(t){let e=[],r=0,i=0;for(let s=0;s<t.length;s++){let n=t[s];n==="("||n==="["||n==="{"?r++:n===")"||n==="]"||n==="}"?r--:n===","&&r===0&&(e.push(t.slice(i,s).trim()),i=s+1)}return e.push(t.slice(i).trim()),e}var C=[-1/0,1/0],it={minRoughness:()=>0,preservesInput:!1,zeroMetalness:!1,preservesMetalness:!1,unitOcclusion:!1,preservesOcclusion:!1,hasDerivatives:!0},Tr={minRoughness:t=>Math.max(0,Math.min(1,t)),preservesInput:!0,zeroMetalness:!1,preservesMetalness:!0,unitOcclusion:!1,preservesOcclusion:!0,hasDerivatives:!1},qr=new WeakMap,Fr=new WeakMap;function Ie(t){let e=t.match(/^(?:(\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?[fh]?)$/);if(!e)return;let r=Number(e[1]);return Number.isFinite(r)?r:void 0}function T(t,e){return Number.isNaN(t)||Number.isNaN(e)||t>e?C:[t,e]}function ge(t,e){return T(t[0]+e[0],t[1]+e[1])}function Ee(t,e){return T(t[0]-e[1],t[1]-e[0])}function st(t){return T(-t[1],-t[0])}function re(t,e){if((!Number.isFinite(t[0])||!Number.isFinite(t[1]))&&(e[0]===0||e[1]===0||e[0]<0&&e[1]>0)||(!Number.isFinite(e[0])||!Number.isFinite(e[1]))&&(t[0]===0||t[1]===0||t[0]<0&&t[1]>0))return C;let r=t[0]*e[0],i=t[0]*e[1],s=t[1]*e[0],n=t[1]*e[1];return T(Math.min(r,i,s,n),Math.max(r,i,s,n))}function Pt(t,e){return e[0]>0||e[1]<0?re(t,[1/e[1],1/e[0]]):C}function Oe(t,e){return T(Math.min(t[0],e[0]),Math.max(t[1],e[1]))}function at(t,e,r){return e[1]<=r[0]?T(Math.max(e[0],Math.min(r[1],t[0])),Math.min(r[1],Math.max(e[0],t[1]))):e[0]<=r[1]?T(Math.min(e[0],r[0]),Math.max(e[1],r[1])):C}function Ar(t,e,r){return r[0]>=0&&r[1]<=1?r[0]===r[1]?ge(re(t,[1-r[0],1-r[0]]),re(e,r)):T(Math.min(t[0],e[0]),Math.max(t[1],e[1])):ge(t,re(Ee(e,t),r))}function ie(t){let e=t.trim();for(;e.startsWith("(")&&e.endsWith(")");){let r=0,i=!0;for(let s=0;s<e.length-1;s++)if(e[s]==="(")r++;else if(e[s]===")"&&(r--,r===0)){i=!1;break}if(!i)break;e=e.slice(1,-1).trim()}return e}function Z(t,e,r,i){let s=0;for(let n=e;n<t.length;n++){let o=t[n];if(o===r)s++;else if(o===i&&(s--,s===0))return n}return-1}function nt(t,e){let r=0,i=0;for(let s=t.length-1;s>=0;s--){let n=t[s];if(n===")")r++;else if(n==="(")r--;else if(n==="]")i++;else if(n==="[")i--;else if(r===0&&i===0&&e.includes(n)){let o=s-1;for(;o>=0&&/\s/.test(t[o]);)o--;if(o<0)continue;let a=t[o];if("(,[+-*/?:=<>!&|".includes(a)||(n==="+"||n==="-")&&(a==="e"||a==="E")&&o>0&&/\d/.test(t[o-1]))continue;return s}}return-1}function O(t,e,r,i,s,n=!1,o=0){if(o>32)return C;let a=ie(t);if(!a)return C;if(a===i)return[s,s];let l=nt(a,"+-");if(l>0){let u=ie(a.slice(0,l)),c=ie(a.slice(l+1));if(a[l]==="-"&&(/^\w+$/.test(u)&&/^\w+$/.test(c)&&e.has(`@floor:${c}:${u}`)||c===`floor(${u})`))return[0,1];let p=O(u,e,r,i,s,n,o+1),w=O(c,e,r,i,s,n,o+1);return a[l]==="+"?ge(p,w):Ee(p,w)}let f=nt(a,"*/");if(f>0){let u=O(a.slice(0,f),e,r,i,s,n,o+1),c=O(a.slice(f+1),e,r,i,s,n,o+1);return a[f]==="*"?re(u,c):Pt(u,c)}if(a[0]==="-")return st(O(a.slice(1),e,r,i,s,n,o+1));if(a[0]==="+")return O(a.slice(1),e,r,i,s,n,o+1);let g=Ie(a);if(g!==void 0)return[g,g];if(/^\w+$/.test(a))return e.get(a)??C;let v=a.match(/^(\w+(?:\.\w+)?)\.[xyz]$/);if(v&&(e.get(`@unit:${v[1]}`)!==void 0||v[1]===`${i.slice(0,-10)}.normal`||v[1]===`${i.slice(0,-10)}.view`))return[-1,1];if(n){let u=a.match(/^(?:textureSample(?:Level|Bias)?|textureLoad)\s*\(/);if(u){let c=Z(a,u[0].length-1,"(",")");if(c>0&&/^(?:\.[rgbaxyzw])?$/.test(a.slice(c+1).trim()))return[0,1]}}let d=a.match(/^(\w+)\s*\(/);if(d&&Z(a,d[0].length-1,"(",")")===a.length-1){let u=d[1],c=bt(a.slice(d[0].length,-1)),p=m=>O(c[m],e,r,i,s,n,o+1);if(u==="f32"&&c.length===1)return p(0);if((u==="sin"||u==="cos")&&c.length===1)return[-1,1];if(u==="fract"&&c.length===1)return[0,1];if(u==="smoothstep"&&c.length===3)return[0,1];if(u==="step"&&c.length===2)return[0,1];if(u==="saturate"&&c.length===1)return at(p(0),[0,0],[1,1]);if(u==="abs"&&c.length===1){let m=p(0);return m[0]>=0?m:m[1]<=0?st(m):T(0,Math.max(-m[0],m[1]))}if(u==="sqrt"&&c.length===1){let m=p(0);return m[0]>=0?T(Math.sqrt(m[0]),Math.sqrt(m[1])):C}if(u==="floor"&&c.length===1){let m=p(0);return T(Math.floor(m[0]),Math.floor(m[1]))}if(u==="ceil"&&c.length===1){let m=p(0);return T(Math.ceil(m[0]),Math.ceil(m[1]))}if(u==="round"&&c.length===1){let m=p(0);return T(Math.round(m[0]),Math.round(m[1]))}if(u==="clamp"&&c.length===3)return at(p(0),p(1),p(2));if(u==="min"&&c.length===2){let m=p(0),h=p(1);return T(Math.min(m[0],h[0]),Math.min(m[1],h[1]))}if(u==="max"&&c.length===2){let m=p(0),h=p(1);return T(Math.max(m[0],h[0]),Math.max(m[1],h[1]))}if(u==="select"&&c.length===3)return Oe(p(0),p(1));if(u==="mix"&&c.length===3)return Ar(p(0),p(1),p(2));if(u==="pow"&&c.length===2){let m=p(0),h=p(1);return m[0]>=0&&Number.isFinite(h[0])&&h[0]===h[1]&&h[0]>0?T(m[0]**h[0],m[1]**h[0]):C}let w=r.get(u);if(w)return w}return C}function me(t,e){for(let r of t.matchAll(/\b(\w+)\s*(?:[+\-*/%&|^]?=(?!=)|\+\+|--)/g))e.set(r[1],C),e.delete(`@unit:${r[1]}`);for(let r of t.matchAll(/&\s*(\w+)\b/g))e.set(r[1],C),e.delete(`@unit:${r[1]}`)}function Er(t){let e=new Map,r=new Set;for(let i of t)for(let s of i.keys())r.add(s);for(let i of r){let s;for(let n of t){let o=n.get(i)??C;s=s?Oe(s,o):o}e.set(i,s??C)}return e}function ce(t,e,r,i,s,n,o=!1){let a=0,l=t.length,f=()=>{for(;a<l&&(/\s/.test(t[a])||t[a]===";");)a++},g=v=>t.startsWith(v,a)&&(a+v.length>=l||!/\w/.test(t[a+v.length]));for(;;){if(f(),a>=l)return!1;if(t[a]==="{"){let h=Z(t,a,"{","}");if(h<0)return!1;let b=new Map(e),P=ce(t.slice(a+1,h),b,r,i,s,n,o);for(let y of e.keys())b.has(y)&&e.set(y,b.get(y));if(a=h+1,P)return!0;continue}if(g("if")){let h=[],b,P=!0;for(;;){let S=a+2,B=(()=>{let M=S,G=0;for(;M<l;){let $=t[M];if($==="(")G++;else if($===")")G--;else if($==="{"&&G===0)return M;M++}return-1})();if(B<0){P=!1;break}let L=Z(t,B,"{","}");if(L<0){P=!1;break}for(h.push({cond:t.slice(S,B),body:t.slice(B+1,L)}),a=L+1;a<l&&/\s/.test(t[a]);)a++;if(!g("else"))break;for(a+=4;a<l&&/\s/.test(t[a]);)a++;if(!g("if")){if(t[a]==="{"){let M=Z(t,a,"{","}");if(M<0){P=!1;break}b=t.slice(a+1,M),a=M+1}else P=!1;break}}if(!P)return me(t.slice(a),e),!1;let y=[],x=new Map(e);for(let S of h){me(S.cond,x);let B=new Map(x);ce(S.body,B,r,i,s,n,o)||y.push(B)}if(b!==void 0){let S=new Map(x);ce(b,S,r,i,s,n,o)||y.push(S)}else y.push(x);if(!y.length)return!0;let k=Er(y);for(let S of e.keys())e.set(S,k.get(S)??C);continue}if(g("for")||g("while")||g("loop")||g("switch")){let h=a,b=0;for(;h<l;){let x=t[h];if(x==="(")b++;else if(x===")")b--;else if(x==="{"&&b===0)break;h++}let P=h<l?Z(t,h,"{","}"):-1;if(P<0)return me(t.slice(a),e),!1;let y=t.slice(a,P+1);me(y,e);for(let x of y.matchAll(/\breturn\s+([^;]+);/g))n(x[1].trim(),e);a=P+1;continue}let v=a,d=0,u=0;for(;v<l;){let h=t[v];if(h==="(")d++;else if(h===")")d--;else if(h==="{")u++;else if(h==="}")u--;else if(h===";"&&d===0&&u===0)break;v++}let c=t.slice(a,v).trim();if(a=v+1,!c)continue;for(let h of c.matchAll(/&\s*(\w+)\b/g))e.set(h[1],C);if(/^return\b/.test(c))return n(c.slice(6).trim(),e),!0;if(c==="discard")return!0;let p=c.match(/^(?:let|var|const)\s+(\w+)(?:\s*:\s*[^=]+)?(?:\s*=\s*([\s\S]+))?$/);if(p){let h=p[2],b=h?ie(h):"",P=i?i.slice(0,-10):"";if(P.length>0&&(b===`${P}.normal`||b===`${P}.view`))e.set(`@unit:${p[1]}`,[-1,1]),e.set(p[1],C);else{e.delete(`@unit:${p[1]}`);let x=b.match(/^floor\(\s*(\w+)\s*\)$/);x&&e.set(`@floor:${p[1]}:${x[1]}`,[0,1]),e.set(p[1],h?O(h,e,r,i,s,o):C)}continue}let w=c.match(/^(\w+)\s*([+\-*/])?=(?!=)\s*([\s\S]+)$/);if(w){let h=w[1];e.delete(`@unit:${h}`);let b=w[2],P=O(w[3],e,r,i,s,o),y=e.get(h)??C;e.set(h,b==="+"?ge(y,P):b==="-"?Ee(y,P):b==="*"?re(y,P):b==="/"?Pt(y,P):P);continue}let m=c.match(/^(\w+)\s*(?:\+\+|--)$/);m&&e.set(m[1],C)}}function Or(t,e=!1){let r=new Map,i=/\bfn\s+(\w+)\s*\([^)]*\)\s*->\s*f32\s*\{/g,s;for(;(s=i.exec(t))!==null;){let n=s[1],o=s.index+s[0].length-1,a=Z(t,o,"{","}");if(a<0)continue;let l;ce(t.slice(o+1,a),new Map,r,"",0,(f,g)=>{let v=O(f,g,r,"",0,e);l=l?Oe(l,v):v},e),l&&(Number.isFinite(l[0])||Number.isFinite(l[1]))&&r.set(n,l),i.lastIndex=a+1}return r}function de(t,e,r=!1){if(!t)return Tr;let i=r?Fr:qr,s=i.get(t);if(s)return s;let n=e?.config?Q.resolve([t],{names:"random",config:e.config}):we(t),o=jr(be(n),r);return i.set(t,o),o}function bi(t){return de(t).preservesInput}function Dr(t,e,r,i=!1){return de(t,r,i).minRoughness(e)}function Vr(t,e){return de(t,e).hasDerivatives}var se={usesShadow:!0,shadowZero:!1},$e=new WeakMap;function Wr(t){if(!t)return se;let e=$e.get(t);if(e)return e;let r=be(we(t));if(/\b(?:dpdx|dpdy|fwidth)(?:Coarse|Fine)?\s*\(|\btextureSample(?:Bias|Compare)?\s*\(/.test(r))return $e.set(t,se),se;let i=Nr(r);return $e.set(t,i),i}function Nr(t){let e=t.lastIndexOf("fn ");if(e<0)return se;let r=t.slice(e).match(/^fn\s+\w+\s*\(\s*(\w+)\s*:\s*\w+\s*\)\s*->\s*(?:vec3f|vec3\s*<\s*f32\s*>)\s*\{/);if(!r)return se;let i=r[1],s=e+r[0].length,n=t.lastIndexOf("}");if(n<=s)return se;let o=t.slice(s,n),a=new RegExp(`\\b${i}\\s*\\.\\s*(?:albedo|normal|view|direction|color|roughness|metalness|world)\\b`,"g"),l=new RegExp(`\\b${i}\\b`).test(o.replace(a,"")),f=!1,g,v=new Set,d=`(?:dot\\s*\\(\\s*${i}\\s*\\.\\s*normal\\s*,\\s*${i}\\s*\\.\\s*direction\\s*\\)|dot\\s*\\(\\s*${i}\\s*\\.\\s*direction\\s*,\\s*${i}\\s*\\.\\s*normal\\s*\\))`,u="(?:vec3f|vec3\\s*<\\s*f32\\s*>|vec3)\\s*\\(\\s*0(?:\\.0*)?f?(?:\\s*,\\s*0(?:\\.0*)?f?\\s*,\\s*0(?:\\.0*)?f?)?\\s*\\)",c=new RegExp(`^if\\s*\\(\\s*${i}\\s*\\.\\s*shadow\\s*(?:<=|==)\\s*0(?:\\.0*)?f?\\s*\\)\\s*\\{\\s*return\\s+${u}\\s*;\\s*\\}`),p=new RegExp(`^let\\s+(\\w+)(?:\\s*:\\s*f32)?\\s*=\\s*${d}\\s*;`),w=new RegExp(`^if\\s*\\(\\s*(\\w+|${d})\\s*(<=|<)\\s*(-?(?:\\d+\\.?\\d*|\\.\\d+))f?\\s*\\)\\s*\\{\\s*return\\s+${u}\\s*;\\s*\\}`),m=0;for(;m<o.length;){for(;m<o.length&&/\s/.test(o[m]);)m++;if(m>=o.length)break;let h=o.slice(m),b=h.match(c);if(b){f=!0,m+=b[0].length;continue}let P=h.match(p);if(P){v.add(P[1]),m+=P[0].length;continue}let y=h.match(w);if(y){let x=y[1],k=y[2]==="<"?"<":"<=",S=Number(y[3]);if((v.has(x)||x.startsWith("dot"))&&Number.isFinite(S)&&S>-1&&S<=0){(!g||S>g.value||S===g.value&&k==="<=")&&(g={value:S,op:k}),m+=y[0].length;continue}}break}return{usesShadow:l,shadowZero:f,...g?{minFacing:g}:{}}}function jr(t,e=!1){let r=wt(t),i=r?it:{...it,hasDerivatives:!1},s=t.lastIndexOf("fn ");if(s<0)return i;let n=t.slice(s).match(/^fn\s+\w+\s*\(\s*(\w+)\s*:\s*\w+\s*\)\s*->\s*(\w+)\s*\{/);if(!n)return i;let[,o,a]=n,l=s+n[0].length,f=t.lastIndexOf("}");if(f<=l)return i;let g=t.slice(l,f),v=Or(t.slice(0,s),e),d=`${o}.roughness`,u=`${o}.metalness`,c=`${o}.occlusion`,p=!0,w=!1,m=!0,h=!0,b=!0,P=!0,y=(M,G)=>{let $=1,q=0;return ce(g,new Map,v,d,M,(W,F)=>{q++;let A=W.match(/^(\w+)\s*\(([\s\S]*)\)$/);if(!A||A[1]!==a){p=!1,$=0;return}let E=bt(A[2]);if(E.length!==6){p=!1,$=0;return}let H=O(E[2],F,v,d,M,e),N=Number.isFinite(H[0])?Math.max(0,Math.min(1,H[0])):0;if(N<$&&($=N),G){let _=ie(E[3]),X=Ie(_);X!==0&&(m=!1),_!==u&&X!==0&&(h=!1);let fe=ie(E[5]),K=Ie(fe);(K===void 0||K<1)&&(b=!1),fe!==c&&(K===void 0||K<1)&&(P=!1)}},e),G&&(w=q>0),q>0&&p?$:0},x=y(0,!0);if(!w||!p)return i;let k=y(.5,!1),S=y(1,!1),B=x<1&&k>=.5&&S>=1,L=new Map([[0,x],[.5,k],[1,S]]);return{minRoughness:M=>{let G=Math.max(0,Math.min(1,M)),$=L.get(G);if($!==void 0)return $;let q=y(G,!1);return L.size<32&&L.set(G,q),q},preservesInput:B,zeroMetalness:m,preservesMetalness:h,unitOcclusion:b,preservesOcclusion:P,hasDerivatives:r}}function Hr(t){if(!t.textures?.length)return!0;for(let e of t.textures){let r=dr.get(e.texture);if(!r||r.options.format&&r.options.format!=="rgba8unorm")return!1}return!0}function Pe(t,e){return t.ormTexture?0:t.surface?!e&&(t.textures?.length||t.buffers?.length||t.particles)?0:Dr(t.surface,t.roughness,e,Hr(t)):t.roughness}function xt(t,e){return Pe(t,e)<.62||t.clearcoat>0&&t.clearcoatRoughness<.62}function St(t,e){if(t.surface&&!e&&(t.textures?.length||t.buffers?.length||t.particles))return!1;let r=de(t.surface,e);return r.zeroMetalness?!0:r.preservesMetalness&&!(t.metalness>0)&&!t.ormTexture}function _r(t,e,r){if(t.surface&&!e&&(t.textures?.length||t.buffers?.length||t.particles))return!1;let i=!t.ormTexture&&!t.gltf?.occlusion,s=n=>{let o=de(n,e);return o.unitOcclusion||i&&o.preservesOcclusion};return r?r.every(s):s(t.surface)}function Lt(t,e){return!t.clearcoat&&Pe(t,e)>=.9014}function Gt(t,e){return!t.clearcoat&&Pe(t,e)>=1}var Te=class extends WeakMap{byLight=new Map;collect(e){let r=[],i=new Map,s=zr();for(let n of e){if(j(n)?.kind!=="material")continue;let o=pt(n);if(!o)continue;r.push({id:n,asset:o});let a=o.value;if(this.has(a)||a.shading!=="lit"||a.alpha!=="opaque"||!a.depthWrite||!a.tonemapped||a.transmission>0||a.cameraMaterial||a.volume||a.liquid||a.ocean||a.decal||a.vertex||a.instances||a.particles||Ae(a))continue;let l=this.byLight.get(a.light);l||this.byLight.set(a.light,l=new Map);let f=we(a.surface),g=/\bdiscard\s*;/.test(be(f)),v=!xt(a),d=St(a),u=v&&Lt(a),c=u&&Gt(a),p=Number(a.doubleSided)+(a.clearcoat?2:0)+(g?4:0)+(v?8:0)+(d?16:0)+(u?32:0)+(c?64:0),w=`${p}\0${f}`,m=l.get(w);if(!m){let h=i.get(a.light);h||i.set(a.light,h=[]);let b=h[p]??=[];m={group:b,index:b.length},b.push(a.surface??yt),b.length===s&&(h[p]=void 0),l.set(w,m)}this.set(a,m)}return r}},ot=new WeakMap;function Mt(){let t=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:t,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:t,sampler:{type:"comparison"}},{binding:2,visibility:t,texture:{sampleType:"depth"}},{binding:3,visibility:t|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function Xr(t){let e=ot.get(t);if(e)return e;let r=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,i=t.createBindGroupLayout({entries:[{binding:0,visibility:r,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:yr*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),s=t.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:r,buffer:{type:"uniform"}}]}),n=t.createBindGroupLayout({entries:Mt()}),o=t.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),a=t.createPipelineLayout({bindGroupLayouts:[i,s,n]}),l=t.createPipelineLayout({bindGroupLayouts:[i,s]}),f=t.createPipelineLayout({bindGroupLayouts:[i,s,o]}),g=t.createPipelineLayout({bindGroupLayouts:[i]}),v=t.createSampler({minFilter:"linear",magFilter:"linear"}),d=t.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),u=t.createBuffer({size:ye*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),c={renderers:new Set,pooledMeshes:new Map,surfaces:new Te,shaderModules:new Map,sharedLayout:i,batchLayout:s,shadowLayout:n,atlasTileReadLayout:o,materialLayout:a,dirShadowLayout:l,atlasShadowLayout:f,clearLayout:g,reflectionSampler:v,shadowSampler:d,defaultAttrsBuffer:u,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,compiling:[],coreMsaa:new Map,coreSky:new Map,reflectionSky:new Map,displayLayers:new Map},p=ft(({kind:w,id:m})=>{w==="mesh"&&Bt(c.pooledMeshes,m,u)});return t.lost.then(w=>{if(p(),c.pooledMeshes.clear(),c.pooledTextures?.dispose(),w.reason!=="destroyed")for(let m of c.renderers)m.onError(new Error(`WebGPU device lost: ${w.message}`))}),ot.set(t,c),c}function te(t,{pass:e,reflectionBound:r=!1,reflect:i=!1,multisampled:s=!0,maps:n,skin:o,liquidShade:a="",environment:l,areaLight:f,survey:g="",ssr:v,probeMirror:d=!0,dielectric:u=!1,unitOcclusion:c=!1,matteSpread:p=!1,fullRough:w=!1,localShadows:m=!0,multiProbeVolumes:h=!0,dirShadowMask:b=7,dirShadowCascades:P=4,display:y=!1,surfaces:x=[]}={}){if(e==="motion"||e==="shadow"){let{vertex:U,particles:R,instances:D}=t;t={vertex:U,particles:R,instances:D,alpha:e==="shadow"&&t.alpha==="mask"?"mask":void 0}}else if(e==="survey"){let{vertex:U,particles:R,instances:D,surface:ae,shading:zt}=t;t={vertex:U,particles:R,instances:D,surface:ae,shading:zt,alpha:t.alpha==="mask"?"mask":void 0}}let k=!!t.ocean,S=!!t.decal,B=!!t.liquid||(t.transmission??0)>0||S,L=t.particles&&n?n.maps.length-1:-1,M=L<0?void 0:`particle = data${L}[instance];${t.particles?.placement}`,G=x[0]??t.surface,$=x.slice(1).map((U,R)=>({hook:U,name:R?`surface${R+2}`:"secondSurface"})),q=e==="shadow"&&t.alpha!=="mask",W=!!(e&&(e==="motion"||q)&&!t.vertex&&!t.particles&&!o),F=e==="shadow"||!e&&!t.shading,A=e==="shadow"&&t.alpha==="mask"||!e&&!t.shading,E=`
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${t.alpha==="mask"};
const reflectionPass: bool = ${i};
const generatedBatch: bool = ${!!(t.instances||t.particles)};
const vertexHook: bool = ${!!t.vertex};
const volumeOutput: bool = ${!!t.volume};
const decalOutput: bool = ${!!t.decal};
${br(t,L<0?void 0:`Element${L}`,o,e)}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${o?"let local = skinVertex(in, instance);":""}
  ${(o&&M?M.replaceAll("in.position","local.position").replaceAll("in.normal","local.normal"):M)??(t.instances?W?`
  let m = instancePlacement(${t.instances.levels?"in.slot":"instance"});
  return place((m * vec4f(in.position, 1.0)).xyz, vec3f(0.0, 1.0, 0.0), instance);
`:`
  let m = instancePlacement(${t.instances.levels?"in.slot":"instance"});
  let a = m[0].xyz;
  let b = m[1].xyz;
  let c = m[2].xyz;
  let cofactors = mat3x3f(cross(b, c), cross(c, a), cross(a, b));
  let normal = normalize(cofactors * ${o?"local.normal":"in.normal"} * sign(dot(a, cofactors[0])));
  var placed = place((m * vec4f(${o?"local.position":"in.position"}, 1.0)).xyz, normal, instance);
  if (vertexHook || decalOutput) {
    placed.local = ${o?"local.position":"in.position"};
    placed.transform = placed.transform * m;
  }
  return placed;
`:W?"return place(in.position, vec3f(0.0, 1.0, 0.0), instance);":`return place(${o?"local.position, local.normal":"in.position, in.normal"}, instance);`)}
}
${n?.declarations??""}
${W?"":`fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${t.vertex?"userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))":"VertexOutput(placed.world, placed.normal, in.custom)"};
}`}
${F?`fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${t.vertex?"materialVertex(in, placed, instanceCustom(placed.entity)).world":"placed.world"};
}`:""}
${A?`@fragment fn shadowMask(in: ShadowVertex) {
  if (${n?.alpha??"in.alpha"} < matUniform.emissive.w) { discard; }
}`:""}
${e==="shadow"?"":k&&r&&rr||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
`,H=t.shading!=="unlit"||t.cameraMaterial||B&&!S,N=t.cameraMaterial,_=(t.alpha==="blend"||t.alpha==="premultiplied")&&!B&&!t.depthWrite,X=!k&&!Ir(t.light),fe=e?"":N?.format&&!N.code?Pr(N.format,t.shading==="lit"):`
${H?xr(t,l,f,v,X,d,u,c,p,w,m,h,_,b,P):""}
${Sr(t.decal,t.shading!=="lit",!k,!!t.volume,_,t.alpha==="multiply")}
${!t.shading||k?gt(l):""}
fn blendColor(color: vec4f) -> vec4f {
  ${y?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`:`let rgb = clamp(color.rgb, vec3f(0.0), vec3f(${ir}.0));`}
  return ${t.alpha==="premultiplied"?"vec4f(rgb * color.a, color.a)":"vec4f(rgb, color.a)"};
}
${r?Mr:""}
${r&&(B||t.reads)?$r(s):""}
${r&&t.reads?Br:""}
${r&&B&&!S?k?Cr:t.liquid?a:Ur:kr}
`,K=`
${n?.normalFunction??""}
fn evalSurface(in: VertexOut, n: vec3f, view: vec3f, screen: vec2f) -> Surface {
  ${n?.orm??"let orm = vec3f(1.0);"}
  let input = SurfaceInput(
    ${n?.color??"in.color"}, in.world, in.local, ${n?.normal??"n"}, n, view, in.uv, in.custom,
    frame.camera.w, matUniform.pbr.x * orm.g, matUniform.pbr.y * orm.b,
    screen, in.instanceCustom, ${n?.emission??"matUniform.emissive.rgb"}, ${n?.occlusion??"1.0"}
  );
  ${$.map(({name:U},R)=>`if (matUniform.pbr.z == ${R+1}.0) { return ${U}(input); }`).join(`
  `)}
  return userSurface(input);
}
`,J=e==="survey"?`
${E}
${K}
${g}
`:e?E:`
${E}
${fe}
${K}
`,De=[t.vertex,t.instances?.place,t.volume,t.liquid,t.ocean,G,t.light,...n?.maps.flatMap(U=>U.kind==="buffer"?[U.data.data]:[U.slot?.texture,U.slot?.sampler])??[],...$.map(({hook:U})=>U)],xe=et.get(J)??[],Ve=xe.find(({keys:U})=>U.every((R,D)=>R===De[D]));if(Ve)return Ve.code;let We={...n?.externals,Surface:ze,SurfaceInput:ht,LightInput:or,VertexInput:cr,VertexOutput:ur,...t.vertex&&{userVertex:t.vertex},...t.instances&&{instancePlacement:t.instances.place},volumeScatter:t.volume??ke.volume,liquidSurface:t.liquid??ke.liquid,oceanShoal:t.ocean??ke.ocean,userSurface:G??yt,...Object.fromEntries($.map(({hook:U,name:R})=>[R,U])),...t.light&&{userLight:t.light}},Ct=Object.keys(We).join("|"),Rt=new RegExp(String.raw`\b(?<![\p{XID_Continue}$.])(?:${Ct})(?![\p{XID_Continue}$])`,"gu"),Se=[...J.matchAll(Rt)],ee=J;if(Se.length){let U=Q.resolve({names:"random",config:n?.config,externals:We,template:"\0"+Se.map(D=>D[0]).join("\0")}).split("\0");ee=U[0];let R=0;for(let[D,ae]of Se.entries())ee+=J.slice(R,ae.index)+U[D+1],R=ae.index+ae[0].length;ee+=J.slice(R)}if(!e){for(let[U,R]of[["sceneDepth","distanceBehind"],["sceneDepth","sampleSceneDepth"],["sceneColor","sampleSceneColor"]])if(!t.reads?.[U]&&new RegExp(`\\b${R}`).test(ee))throw new Error(`Scene.${R} needs reads: { ${U}: true } on Scene.material`)}return xe.push({keys:De,code:ee}),et.set(J,xe),ee}function Kr(t){switch(t){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var kt=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:ye,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}],qe={arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"}]},Yr={arrayStride:ye,attributes:[]},$t={arrayStride:4,stepMode:"instance",attributes:[{shaderLocation:9,offset:0,format:"uint32"}]};function lt(t){return t?[qe,Yr,$t]:[qe]}function Be(t,e,r,i=!1,s=i?kt:[qe]){return{layout:e,vertex:{module:t,entryPoint:r===4?"atlasShadowMain":"shadowMain",buffers:s,constants:r===4?void 0:{shadowLayer:r}},fragment:i?{module:t,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:r===4?"depth32float":"depth16unorm",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function Zr(t){for(let r=0;r<t.length;r++)if(t[r]>65535)return t;let e=new Uint16Array(t.length+t.length%2);return e.set(t),e}function Fe(t,e){t.vertices.destroy(),t.attrs!==e&&t.attrs.destroy(),t.indices.destroy(),t.skin?.destroy()}function Bt(t,e,r){let i=t.get(e);i&&(Fe(i,r),t.delete(e))}var Qr=new Float32Array(28);function ct(t,e){if(t)for(let[r,i]of t)e?.has(i)||(t.delete(r),Ft(i))}function Ut(t){return!!(t.colorTexture||t.ormTexture||t.normalTexture||t.detailNormalTexture||t.emissiveTexture||t.gltf?.occlusion)}function Ae(t){return Ut(t)||t.textures?.length||t.buffers?.length||t.particles}var Jr=t=>t instanceof Error?t:new Error(String(t)),Ue=()=>import("./sceneLights.js").then(({sceneLights:t})=>t(ue)),ut=class t{constructor(e,r,i,s,n){this.device=e;this.outputFormat=i;this.sceneFormat=s;this.world=n;this.quality=r,this.msaaCount=r.msaa,this.localShadows=this.hasLocalLightShadow(),this.multiProbeVolumes=n.count(le)>1,this.syncDirectionalShadowFeatures();let o=Me.findLastIndex(l=>n.count(l))+1;this.laterComponents=Me.slice(0,o),this.unusedComponents=[...Me.slice(o),...wr.filter(l=>!n.count(l))];let a=Xr(e);this.deviceCache=a,this.sharedLayout=a.sharedLayout,this.batchLayout=a.batchLayout,this.shadowLayout=a.shadowLayout,this.atlasTileReadLayout=a.atlasTileReadLayout,this.materialLayout=a.materialLayout,this.reflectionSampler=a.reflectionSampler,this.shadowSampler=a.shadowSampler,this.defaultAttrsBuffer=a.defaultAttrsBuffer,this.texturedLayouts=a.texturedLayouts,this.pipelines=a.pipelines,this.pendingPipelines=a.pendingPipelines,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:Je*vr,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*Qe,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:Ze*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:Ze*r.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubAsset=At(n,l=>{this.requestAsset(l)&&(this.assetsChanged=!0,n.requestRender())}),this.unsubEvict=ft(l=>{if(this.nativeAssetIds.delete(l.id),l.kind==="texture")this.lutIds.delete(l.id),this.environment?.gpu.textureIds.delete(l.id);else if(l.kind==="renderTarget")this.outputs?.evict(l.id);else if(l.kind==="compute")this.computes?.evict(l.id),this.computeIds.delete(l.id);else if(l.kind==="buffer")this.countBufferIds.delete(l.id);else if(l.kind==="effect")this.effects?.evict(l.id),this.effectIds.delete(l.id);else if(l.kind==="mesh")Bt(this.meshBuffers,l.id,this.defaultAttrsBuffer);else if(l.kind==="material"){let f=this.materialGpus.get(l.id);f&&(f.uniform.destroy(),this.materialGpus.delete(l.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,r){this.loads++,Promise.resolve(e).then(()=>{this.disposed||je(r)},i=>{this.disposed||this.onError(Jr(i))}).finally(()=>this.loads--)}surveys=new Map;probesReady=!1;compileSurveys(){this.load(this.buildSurveys(),I)}async buildSurveys(){for(;this.surveys.size&&!this.disposed;){if(this.pendingMaterials.size){await Promise.allSettled(this.pendingMaterials.values());continue}let e=[...this.surveys].slice(0,4);for(let[r]of e)this.surveys.delete(r);await Promise.all(e.map(([,r])=>r()))}this.probesReady=!0}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;loadingPost;ocean;loadingOcean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;effects;computes;cameraMaterials;instanceLevels;loadingLevels;lightProbes;occlusion;loadingLightProbes;loadingCameraMaterials;loadingComputes;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;ssr;loadingSsr;ssrRoughnessCeiling=0;ssrCeilingRevision=0;localShadows=!1;multiProbeVolumes=!1;dirShadowMask=0;dirShadowCascades=0;effectIds=new Set;computeIds=new Set;countBufferIds=new Set;size=[0,0];stretched=!1;msaaCount;nativeAssetIds=new Set([I]);assetsChanged=!1;lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;unsubAsset;quality;laterComponents;unusedComponents;static async requestDevice(){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let e=await qt(navigator.gpu);if(!e)throw new Error("No WebGPU adapter is available");return It(e),e}static async create(e,r,i){let s=navigator.gpu.getPreferredCanvasFormat(),n=nr(i),o=e.count(Le)>0||e.count(jt)>0||e.count(Nt)>0;if(o)for(let f of e.query(Le)){let g=f.get(Le);if(g.clear==="color"&&g.clearColor.w<1){o=!1;break}}let a=ar(r,o),l=new t(r,n,s,a,e);l.deviceCache.renderers.add(l);try{e.forEachReferencedAsset(d=>l.requestAsset(d)),l.reflectionsEnabled=e.count(Ht)>0;for(let d of e.query(_e)){let{lut:u}=d.get(_e);u&&l.lutIds.add(u)}let f=Array.from(l.nativeAssetIds).some(d=>j(d)?.kind==="material"&&pt(d)?.value.tonemapped===!1),g=Promise.all([(e.count(Y)||e.count(Ce)||e.count(Re))&&l.loadEnvironment(),e.count(le)&&l.loadLightProbes(),e.count(Ot)&&l.loadAreaLights(),e.count(oe)&&l.loadSsr()]);l.loadingPost=sr.create(r,s,a).then(d=>{if(l.disposed)return d.dispose();l.post=d});let v=n.antialias==="taa"?l.loadTemporal():e.count(Wt)&&l.loadLens("motionBlur");return await Promise.all([l.loadingPost,l.needsOutputs&&l.loadOutputs(),l.effectIds.size&&l.loadEffects(),(l.computeIds.size||l.countBufferIds.size)&&l.loadComputes(),e.count(Dt)&&l.loadLens("depthOfField"),g.then(()=>l.prepareCorePipelines()),Promise.all([g,v]).then(()=>l.prepareMaterials()),f&&l.loadDisplayLayer(),l.lutIds.size&&l.loadTextures(),e.count(Et)&&l.loadDepthOverlay("ao"),e.count(Xt)&&l.loadDepthOverlay("volumetricFog")]),l}catch(f){throw l.dispose(),f}}shadowEntries(){return Mt()}pipelineLayout(e){let r=e.map(V).join(":"),i=this.deviceCache.pipelineLayouts.get(r);return i||(i=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(r,i)),i}createLiquidBindings(e){let r=e?"1":"0",i=this.deviceCache.liquidBindings.get(r);if(i)return i;let s=GPUShaderStage.FRAGMENT,n=GPUShaderStage.VERTEX|s,o=[{binding:0,visibility:s,texture:{sampleType:"float"}},{binding:1,visibility:s,sampler:{type:"filtering"}},{binding:2,visibility:s,texture:{sampleType:"float"}},{binding:3,visibility:s,texture:{sampleType:"depth",multisampled:!1}}];return e&&o.push({binding:4,visibility:n,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:s,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:n,sampler:{type:"filtering"}}),i=this.device.createBindGroupLayout({entries:o}),this.deviceCache.liquidBindings.set(r,i),i}createBatchLayout(e,r){let i=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];return e.length&&i.push(...this.textures.materialLayoutEntries(e)),r&&i.push({binding:r.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:i})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:r,materialLayoutEntries:i}])=>{if(this.disposed)return;let s=this.deviceCache.pooledTextures??=new e(this.device);this.textures={uploads:new e(this.device,s),materialTextures:r,materialLayoutEntries:i}})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}shaderSource(e){let r=this.deviceCache.shaderModules,i=r.get(e);return i||r.set(e,i={id:r.size}),i}shaderModule(e){let r=this.shaderSource(e),i=r.module?.deref();if(i)return i;let s=this.device.createShaderModule({code:globalThis.__peachStartWorldRenderer?e:fr(e)});return r.module=new WeakRef(s),s}compilePipelineAsync(e,r,i=!0){let s=this.pipelines.get(e);if(s)return Promise.resolve(s);let n=this.pendingPipelines.get(e);if(!n){let o=this.deviceCache.compiling,a=i&&o.length>=Tt()?o.shift():void 0,l=()=>this.device.createRenderPipelineAsync(r());n=(a?a.then(l,l):l()).then(f=>(this.pipelines.set(e,f),this.pendingPipelines.delete(e),f)).catch(f=>{throw this.pendingPipelines.delete(e),f}),i&&o.push(n),this.pendingPipelines.set(e,n)}return n}createSkyPipeline(e,r){let i=this.shaderModule(Gr(e,r?.shader));return this.device.createRenderPipelineAsync({layout:r?this.pipelineLayout([this.sharedLayout,r.emptyLayout,r.layout]):this.deviceCache.clearLayout,vertex:{module:i,entryPoint:"skyVertex"},fragment:{module:i,entryPoint:"skyFragment",targets:[{format:this.sceneFormat}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){let e=()=>{let i=this.deviceCache.reflectionSky.get(this.sceneFormat);return i||(i=this.createSkyPipeline(!0).catch(s=>{throw this.deviceCache.reflectionSky.delete(this.sceneFormat),s}),this.deviceCache.reflectionSky.set(this.sceneFormat,i)),i},{environment:r}=this;return this.loadingReflectionSky??=Promise.all([r?r.reflectionSky??this.createSkyPipeline(!0,r.gpu):e(),this.world.nativeWorld?.(6,4)]).then(([i])=>{this.disposed||(r?r.reflectionSky=i:this.reflectionSky=i)}).catch(i=>{throw this.loadingReflectionSky=void 0,i})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let r=await e.create(this.device,this.shadowEntries(),this.laterComponents.includes(le),!this.unusedComponents.includes(Ce),!this.unusedComponents.includes(Re),this.sceneFormat,!this.unusedComponents.includes(Y));if(this.disposed){r.neutral.destroy();return}for(let n of this.world.query(Y))r.textureIds.add(n.get(Y).texture);let[i,s]=await Promise.all([this.createSkyPipeline(!1,r),this.reflectionsEnabled?this.createSkyPipeline(!0,r):void 0,r.textureIds.size&&this.loadTextures(),this.reflectionsEnabled&&this.world.nativeWorld?.(6,4)]);this.disposed?r.neutral.destroy():this.environment={gpu:r,sky:i,reflectionSky:s}})}loadLevels(){return this.loadingLevels??=Promise.all([import("./instanceLevels.js"),this.world.nativeWorld?.(6,2)]).then(([{InstanceLevels:e}])=>{this.instanceLevels=new e(this.device)})}loadLightProbes(){return this.loadingLightProbes??=Promise.all([import("./lightProbesGpu.js"),this.loadEnvironment(),this.world.nativeWorld?.(6,1),Ue()]).then(async([{LightProbesGpu:e,materialProbesWGSL:r},,,i])=>{let s=this.deviceCache,n=await(s.lightProbes??=e.create(this.device,i).catch(o=>{throw s.lightProbes=void 0,o}));this.disposed||!this.environment||(this.environment.gpu.shader+=r,this.lightProbes=n)})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}currentSsrRoughnessCeiling(){let e=0;for(let r of this.world.query(oe)){let i=r.get(oe).maxRoughness;i>e&&(e=i)}return Math.min(1,Math.max(.05,e||.55))}usesSsr(e,r,i){if(!r||e.shading!=="lit"||e.cameraMaterial||!this.ssr)return!1;let s=this.ssrRoughnessCeiling;return Pe(e,i)<s||e.clearcoat>0&&e.clearcoatRoughness<s}loadSsr(){return this.loadingSsr??=Promise.all([import("./ssrGpu.js"),this.world.nativeWorld?.(6,4)]).then(async([{ssrGpu:e,ssrWGSL:r}])=>{let i=await e(this.device,1,this.sceneFormat);this.disposed?i.dispose():(this.ssrRoughnessCeiling=Math.max(this.ssrRoughnessCeiling,this.currentSsrRoughnessCeiling()),this.ssr={gpu:i,wgsl:r})})}hasLocalLightShadow(){if(this.world.count(ne)===0||this.world.count(Ke)===0&&this.world.count(Ye)===0)return!1;for(let e of this.world.query(ne))if(this.world.has(e.id,Ke)||this.world.has(e.id,Ye))return!0;return!1}syncDirectionalShadowFeatures(){let e=Math.min(4,this.quality.maxCascades);if(this.dirShadowMask===7&&this.dirShadowCascades>=e||this.world.count(ne)===0||this.world.count(Xe)===0)return!1;let r=this.dirShadowMask,i=this.dirShadowCascades;for(let s of this.world.query(ne)){if(!this.world.has(s.id,Xe))continue;let n=s.get(ne).filter;r|=n==="pcss"?4:n==="pcf"?2:1;let o=3;this.world.has(s.id,_t)?o=3:this.world.has(s.id,He)&&(o=Math.max(1,Math.min(4,s.get(He).count)));let a=Math.min(o,e);a>i&&(i=a)}return r===this.dirShadowMask&&i===this.dirShadowCascades?!1:(this.dirShadowMask=r,this.dirShadowCascades=i,!0)}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3|+!!this.lightProbes<<4|+!!this.ssr<<5|Number(this.localShadows)<<6|Number(this.multiProbeVolumes)<<7|this.dirShadowMask<<8|this.dirShadowCascades<<11|this.ssrCeilingRevision<<14}directionalShadows(e){let r=Array(4).fill(e(0));for(let i=1;i<Math.min(4,this.quality.maxCascades);i++)r[i]=e(i);return r}async prepareCorePipelines(){let e=this.deviceCache,r,i,s=()=>r??=this.shaderModule(te({},{pass:"shadow"})),n=()=>i??=this.shaderModule(Lr),o=this.directionalShadows(c=>this.compilePipelineAsync(`dir-shadow/${c}`,()=>Be(s(),e.dirShadowLayout,c)));e.coreBase||(e.coreBase=Promise.all([this.device.createRenderPipelineAsync(Be(s(),e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:n(),entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule(er),entryPoint:"assign"}})]).then(([c,p,w])=>({atlasShadow:c,atlasClear:p,cluster:w})).catch(c=>{throw e.coreBase=void 0,c}));let a=`${this.msaaCount}:${this.sceneFormat}`,l=e.coreMsaa.get(a);if(!l){let c=n(),p=w=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:c,entryPoint:"depthClearVertex"},fragment:{module:c,entryPoint:"cameraClear",targets:[{format:this.sceneFormat,writeMask:w?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}});l=Promise.all([p(!1),p(!0)]).then(([w,m])=>({clear:[w,m]})).catch(w=>{throw e.coreMsaa.delete(a),w}),e.coreMsaa.set(a,l)}let f;this.environment||(f=e.coreSky.get(a),f||(f=this.createSkyPipeline(!1).catch(c=>{throw e.coreSky.delete(a),c}),e.coreSky.set(a,f)));let[g,v,d,u]=await Promise.all([e.coreBase,l,Promise.all(o),f,this.reflectionsEnabled&&this.loadReflectionSky()]);this.shadowPipelines=d,this.atlasShadowPipeline=g.atlasShadow,this.atlasClearPipeline=g.atlasClear,this.skyPipeline=this.environment?.sky??u,this.clearPipelines=v.clear,this.clusterPipeline=g.cluster}currentMaterial(e){return!this.disposed&&this.nativeAssetIds.has(e.id)&&j(e.sourceId)?.version===e.version}ensureMaterialGpu(e,r){let{id:i,value:s}=e,n=this.materialGpus.get(i),o=n?.features===this.materialFeatures?n:void 0;if(o?.version===e.version&&(!r||o.skin))return o;if(s.liquid&&!s.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),i),r&&!o?.skin?void 0:o;if(Ae(s)&&!this.textures)return this.load(this.loadTextures(),i),r&&!o?.skin?void 0:o;let a=this.materialFeatures,l=`${i}:${e.version}:${a}:${!!r}`;if(this.pendingMaterials.has(l))return r&&!o?.skin?void 0:o;let f=this.textures?.materialTextures(s),g=this.materialBatchLayout(f?.maps),v=r?this.materialBatchLayout(f?.maps,r):void 0,d=!0,u=!0,c=y=>{let x=this.pipelines.get(y);return x||(!this.probesReady&&y.startsWith("survey/")?u=!1:d=!1),x},p=this.materialPipelines(s,f,g,c),w=r?this.materialPipelines(s,f,v,c,r):void 0,m=y=>{let[x,k,S,B,L,...M]=y;if(!x)return;let G=[];for(let $ of M){if(!$)return;G.push($)}return[x,k,S,B,L,...G]},h=d?m(p):void 0,b=d&&w?m(w):void 0;if(d&&h&&(!r||b)){let y=this.installMaterialGpu(e,h,g,f,n?.uniform);if(r&&b&&v){let[x,k,S,B,L,...M]=b;y.skin={scene:x,reflection:k,motion:S,display:B,survey:L,shadows:M,layout:v}}return u||this.surveyLater(i,y,this.materialCompilers(s,f,g)[4],r&&this.materialCompilers(s,f,v,r)[4]),y}let P=Promise.all([this.compileMaterial(s,f,g),r&&v?this.compileMaterial(s,f,v,r):void 0]).then(([y,x])=>{if(!this.currentMaterial(e)||this.materialFeatures!==a)return;let k=this.installMaterialGpu(e,y.pipelines,g,f,this.materialGpus.get(i)?.uniform);if(x&&v){let[S,B,L,M,G,...$]=x.pipelines;k.skin={scene:S,reflection:B,motion:L,display:M,survey:G,shadows:$,layout:v}}this.surveyLater(i,k,y.survey,x?.survey)}).finally(()=>{this.pendingMaterials.delete(l)});return this.pendingMaterials.set(l,P),this.load(P,i),r&&!o?.skin?void 0:o}oceanBindings(){return this.oceanSurface??=tr(this.device,this.createLiquidBindings(!0)),this.oceanSurface.gpu}loadOcean(){return this.loadingOcean??=Promise.resolve().then(async()=>{if(this.disposed)return;let e=this.oceanBindings(),[{OceanWaves:r}]=await Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)]);if(this.disposed)return;let i=await r.create(this.device,e);this.disposed?i.dispose():this.ocean=i}).catch(e=>{throw this.loadingOcean=void 0,e})}materialCompilers(e,r,i,s){return this.materialPipelines(e,r,i,(n,o)=>()=>this.compilePipelineAsync(n,o,!n.startsWith("survey/")),s)}async compileMaterial(...e){let[r,i,s,n,o,...a]=this.materialCompilers(...e),l=this.probesReady?void 0:o;return{pipelines:await Promise.all([r(),i?.(),s?.(),n?.(),l?void 0:o?.(),...a.map(g=>g())]),survey:l}}surveyLater(e,r,i,s){!i&&!s||(this.surveys.set(e,async()=>{let[n,o]=await Promise.all([i?.(),s?.()]);this.materialGpus.get(e)===r&&(r.survey=n,r.skin&&(r.skin.survey=o))}),this.probesReady&&this.compileSurveys())}async prepareMaterials(){let e=this.deviceCache.surfaces.collect(this.nativeAssetIds);await Promise.all([e.some(({asset:r})=>r.value.ocean)&&this.loadOcean(),...e.map(async({id:r,asset:i})=>{if(r!==i.id)return;Ae(i.value)&&await this.loadTextures(),i.value.liquid&&!i.value.ocean&&await this.loadLiquidShade();let s=this.textures?.materialTextures(i.value),n=this.materialBatchLayout(s?.maps),{pipelines:o,survey:a}=await this.compileMaterial(i.value,s,n);this.currentMaterial(i)&&this.surveyLater(r,this.installMaterialGpu(i,o,n,s),a)})])}materialBatchLayout(e=[],r){if(!e.length&&!r)return;let i=[r?"skin":"",...e.map(n=>n.kind!=="buffer"&&n.slot?`${n.kind}+`:n.kind)].join("/"),s=this.texturedLayouts.get(i);return s||this.texturedLayouts.set(i,s=this.createBatchLayout(e,r)),s}materialPipelines(e,r,i,s,n){let o=[...kt,...n?[n.skinVertexLayout]:[],...e.instances?.levels?[$t]:[]],a=this.environment?.gpu,l=e.cameraMaterial,f=!!(e.liquid||e.decal||e.reads)||e.transmission>0,g=(e.alpha==="opaque"||e.alpha==="mask")&&!f,v=g&&!l&&!e.volume?this.lightProbes:void 0,d=this.usesSsr(e,g,r)?this.ssr:void 0,u=xt(e,r),c=r?void 0:this.deviceCache.surfaces.get(e)?.group,p=St(e,r),w=_r(e,r,c),m=Lt(e,r),h=Gt(e,r),b=dt()?c:void 0,P=!Ut(e)&&!(b??[e.surface]).some(L=>Vr(L,r)),y=(L,M=!1,G=!1)=>G?te(e,{pass:"survey",maps:r,skin:n,survey:v?.survey(P),surfaces:b}):te(e,{reflectionBound:!L&&f,reflect:L,multisampled:!1,maps:r,skin:n,liquidShade:this.liquidShade,environment:a?.shader,areaLight:this.areaLight,ssr:!L&&!M?d?.wgsl:void 0,probeMirror:u,dielectric:p,unitOcclusion:w,matteSpread:m,fullRough:h,localShadows:this.localShadows,multiProbeVolumes:this.multiProbeVolumes,dirShadowMask:this.dirShadowMask,dirShadowCascades:this.dirShadowCascades,display:M,surfaces:c}),x=y(!1),k=(L,M=!1,G=!1)=>{let $=L||M||G?y(L,M,G):x,q=!L&&!!e.decal,W=!L&&!M&&!G?d:void 0,F=G?v.pipelines.capture:!L&&f?e.ocean?this.oceanBindings().layout:this.liquidBindings:W?.gpu.layout,A=e.shading==="lit"||G||F?a?.layout??this.shadowLayout:void 0,E=G?"r8uint":l?.format??(M?mr:this.sceneFormat),H=L||l?.format||G?1:this.msaaCount,N=G?["survey",e.shading,V(i??this.batchLayout),V(a?.layout??this.shadowLayout),V(F),this.shaderSource($).id].join("/"):[e.alpha,e.shading,L,M,E,e.liquid,q,!!W,e.depthWrite,e.doubleSided,H,V(i??this.batchLayout),A?V(A):0,F?V(F):0,this.shaderSource($).id].join("/");return s(N,()=>{let _=i||F||a||!A?this.pipelineLayout([this.sharedLayout,i??this.batchLayout,...A?[A]:[],...F?[F]:[]]):this.materialLayout,X=this.shaderModule(l?.code?.($)??$);return{layout:_,vertex:{module:X,entryPoint:"vertexMain",buffers:o},fragment:{module:X,entryPoint:G?e.shading==="lit"?"captureLit":"captureUnlit":e.shading==="lit"?"litMain":"unlitMain",targets:[{format:E,blend:l?.format||G?void 0:Kr(e.alpha),...G?{writeMask:0}:void 0}]},primitive:{topology:"triangle-list",cullMode:G?"none":q?"front":e.doubleSided?"none":"back",frontFace:L?"cw":"ccw"},depthStencil:G?void 0:{format:"depth32float",depthWriteEnabled:q?!1:e.depthWrite,depthCompare:q?"greater-equal":"less"},multisample:{count:H}}})},S=this.effects?.postPipelines.motion,B;if(S&&g&&e.depthWrite&&!l){let L=te(e,{pass:"motion",maps:e.vertex||e.particles?r:void 0,skin:n})+S.vertexWGSL,M=i??this.batchLayout,G=!e.vertex&&!e.particles&&!n?lt(!!e.instances?.levels):o;B=s(`motion/${e.doubleSided}/${this.msaaCount}/${V(M)}/${this.shaderSource(L).id}`,()=>S.material(this.shaderModule(L),this.pipelineLayout([this.sharedLayout,M,S.empty,S.vertices]),G,e.doubleSided,this.msaaCount))}return[k(!1),this.reflectionsEnabled&&g&&!l?k(!0):void 0,B,e.tonemapped||l?void 0:k(!1,!0),v?k(!1,!1,!0):void 0,...!l&&(e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||n))?this.materialShadows(e,r,i,s,o,n):[]]}materialShadows(e,r,i,s,n,o){let a=te(e,{pass:"shadow",maps:e.alpha==="mask"||e.vertex||e.particles?r:void 0,skin:o}),l,f=i??this.batchLayout,g=i?this.pipelineLayout([this.sharedLayout,f]):this.deviceCache.dirShadowLayout,v=i?this.pipelineLayout([this.sharedLayout,f,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,d=V(f),u=e.alpha!=="mask"&&!e.vertex&&!e.particles&&!o?lt(!!e.instances?.levels):n,c=p=>s(`shadow/${e.alpha}/${p}/${d}/${this.shaderSource(a).id}`,()=>Be(l??=this.shaderModule(a),p===4?v:g,p,e.alpha==="mask",u));return[...this.directionalShadows(c),c(4)]}installMaterialGpu(e,[r,i,s,n,o,...a],l,f,g=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})){let v=e.value,d=!!(v.liquid||v.decal||v.reads)||v.transmission>0,u=(v.alpha==="opaque"||v.alpha==="mask")&&!d;this.writeMaterialUniform(g,v);let c={version:e.version,features:this.materialFeatures,uniform:g,scenePipeline:r,reflectionPipeline:i,motion:s,displayPipeline:n,survey:o,shadowVariants:a,layout:l,maps:f?.maps,alpha:v.alpha,liquid:d,ocean:!!v.ocean,ssr:this.usesSsr(v,u,f),sort:v.sort};return this.materialGpus.set(e.id,c),c}writeMaterialUniform(e,r){let i=Qr;i[0]=r.color[0],i[1]=r.color[1],i[2]=r.color[2],i[3]=r.color[3],i[4]=r.emissive[0],i[5]=r.emissive[1],i[6]=r.emissive[2],i[7]=r.alphaCutoff,i[8]=r.roughness,i[9]=r.metalness,i[10]=this.deviceCache.surfaces.get(r)?.index??0,i[11]=r.alpha==="multiply"?1:0,i[12]=r.normalScale??1,i[13]=r.gltf?.strength??1,i[14]=r.clearcoatRoughness,i[15]=r.detailScale??8,i[16]=r.transmission,i[17]=r.ior,i[18]=r.thickness,i[19]=r.clearcoat,i[20]=r.attenuationColor[0],i[21]=r.attenuationColor[1],i[22]=r.attenuationColor[2],i[23]=Number.isFinite(r.attenuationDistance)?r.attenuationDistance:0,i[24]=((r.ior-1)/(r.ior+1))**2*r.specular,i[25]=r.environmentIntensity,i[26]=r.specular,i[27]=r.detailStrength??.35,this.device.queue.writeBuffer(e,0,i)}ensureMeshGpu(e){if(!j(e))return;let i=Vt.resolve(e);if(!i)return;let s=i.value,n=this.world.nativeWorld?.index16,o=i.record.pool&&n&&!s.skin?this.deviceCache.pooledMeshes:this.meshBuffers,a=o.get(i.id),l=a?.version===i.record.version?a:void 0,f=s.skin&&Qt.animated?.has(this.world);if(l&&(!f||l.skin))return l;f&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(b=>{this.disposed||(this.skinGpu=b)}),this.load(this.loadingSkinGpu,I));let g=f&&s.skin?this.skinGpu?.skinBuffer(this.device,s.skin,s.vertices.length/9):void 0;if(l)return l.skin=g,Ne(i.id,i.record.gpu+(g?.size??0)),l;let v=this.device.createBuffer({size:Math.max(36,s.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(v,0,s.vertices);let d=n?Zr(s.indices):s.indices,u=this.device.createBuffer({size:Math.max(4,d.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(u,0,d);let c=lr(s),p=this.defaultAttrsBuffer,w=0;c&&(p=this.device.createBuffer({size:Math.max(ye,c.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(p,0,c),w=c.byteLength);let m=s.vertices.byteLength+u.size+w+(g?.size??0),h={vertices:v,attrs:p,indices:u,index16:d.BYTES_PER_ELEMENT===2,count:s.indices.length,radius:s.radius,skin:g,version:i.record.version};return a&&Fe(a,this.defaultAttrsBuffer),o.set(i.id,h),Ne(i.id,m),h}requestAsset(e){if(this.nativeAssetIds.has(e))return!1;let r=j(e)?.kind;return r==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.loadingPost&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):r==="compute"?this.computeIds.has(e)?!1:(this.computeIds.add(e),this.loadingPost&&!this.loadingComputes?this.load(this.loadComputes(),e):this.loadingPost&&!this.textures&&this.computes?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):r==="buffer"?this.countBufferIds.has(e)?!1:(this.countBufferIds.add(e),this.loadingPost&&!this.loadingComputes&&this.load(this.loadComputes(),e),!0):r!=="mesh"&&r!=="material"&&r!=="renderTarget"?!1:(this.nativeAssetIds.add(e),r==="renderTarget"&&(this.needsOutputs=!0,this.loadingPost&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadComputes(){return this.loadingComputes??=Promise.all([import("./computeGpu.js"),Ue(),this.world.nativeWorld?.(6,2)]).then(async([{ComputeGpu:e},r])=>{if(this.disposed)return;let i=new e(this.device,!1,this.world,r);this.computes=i,!this.textures&&i.needsTextures(this.computeIds)&&await this.loadTextures()})}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount,this.world))})}loadCameraMaterials(){return this.loadingCameraMaterials??=Promise.all([import("./cameraMaterial.js"),this.world.nativeWorld?.(6,1)]).then(([{CameraMaterials:e}])=>{this.cameraMaterials=new e})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:r})=>r(this.device,1,this.sceneFormat)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:r})=>r(this.device,1,te({}),this.sharedLayout,this.shadowLayout,this.sceneFormat))]).then(([,r])=>{this.disposed?r.uniform.destroy():this.depthOverlays[e]=r})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),Ue(),this.world.nativeWorld?.(6,1),this.loadingPost]).then(async([{EffectGpu:e},r])=>{if(this.disposed)return;let i=await e.create(this.device,this.post,this.outputFormat,!1,r);this.disposed||(this.effects=i,await Promise.all([i.prepare(this.effectIds),i.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let r=this.effects;!r||this.disposed||(e==="depthOfField"?await r.loadDepthOfField():r.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:i})=>i(this.device,r,this.quality)))})}async loadTemporal(){let[{temporalGpu:e}]=await Promise.all([import("./temporalGpu.js"),this.loadLens("motionBlur")]),r=this.effects,i=r?.postPipelines.motion;i&&(r.postPipelines.temporal=await e(this.device,r,i.input,this.outputFormat))}requestNativeAssets(e){if(!this.localShadows&&this.hasLocalLightShadow()&&(this.localShadows=!0,this.assetsChanged=!0),!this.multiProbeVolumes&&this.world.count(le)>1&&(this.multiProbeVolumes=!0,this.assetsChanged=!0),this.syncDirectionalShadowFeatures()&&(this.assetsChanged=!0),this.ssr&&this.world.count(oe)>0){let i=this.currentSsrRoughnessCeiling();i>this.ssrRoughnessCeiling&&(this.ssrRoughnessCeiling=i,this.ssrCeilingRevision++,this.assetsChanged=!0)}if(!e?.length)return this.assetsChanged;let r=this.assetsChanged;for(let i of e)if(i===0&&this.oceanSurface)this.loadingOcean||this.load(this.loadOcean(),I);else if(i===1||i===4){let s=i===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(s),I)}else if(i===2)this.load(this.loadEnvironment(),I);else if(i===3)this.load(this.loadAreaLights(),I);else if(i===5||i===6){let s=i===5?"depthOfField":"motionBlur";this.load(this.loadLens(s),I)}else if(i===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),I);else if(i===8)this.load(this.loadCameraMaterials(),I);else if(i===9)this.lightProbes||this.load(this.loadLightProbes(),I);else if(i===10&&!this.occlusion)this.load(Promise.all([import("./occlusionGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{occlusionGpu:s}])=>s(this.device,!1)).then(s=>{this.occlusion=s}),I);else if(i===11&&!this.ssr)this.load(this.loadSsr(),I);else if(j(i)?.kind==="texture"){let s=this.environment?.gpu;if(s){for(let n of this.world.query(Y))if(n.get(Y).texture===i){s.textureIds.has(i)||(s.textureIds.add(i),this.textures||this.load(this.loadTextures(),i),r=!0);break}if(s.textureIds.has(i))continue}if(this.lutIds.has(i))continue;this.lutIds.add(i),this.textures||this.load(this.loadTextures(),i),r=!0}else this.requestAsset(i)&&(r=!0);return r}nativeAssets(){this.assetsChanged=!1;let e=[];for(let d of this.nativeAssetIds){if(j(d)?.kind!=="mesh")continue;let u=this.ensureMeshGpu(d);u&&e.push({id:d,vertices:u.vertices,attrs:u.attrs,indices:u.indices,index16:u.index16,count:u.count,radius:u.radius,lods:Kt(d),skin:u.skin})}let r=[],i=this.cameraMaterials?.variants;if(i)for(let d of i.values())this.nativeAssetIds.delete(d);let s=this.cameraMaterials?.assets(this.world,this.nativeAssetIds);ct(i,this.nativeAssetIds);let n=this.textures?.uploads,o=e.some(d=>d.skin)?this.skinGpu:void 0,a=new Set;for(let{id:d,asset:u}of this.deviceCache.surfaces.collect(this.nativeAssetIds)){let c=this.ensureMaterialGpu(u,o);if(!c)continue;let p=u.value,w=(c.alpha==="opaque"||c.alpha==="mask")&&!c.liquid,m=n&&c.maps?.map(P=>n.bind(P,y=>this.requestAsset(y)));if(m?.includes(void 0))continue;let h;if(p.instances?.levels&&!p.cameraMaterial&&(h=this.instanceLevels?.get(p.instances.place,this.textures?.materialTextures(p),P=>this.load(P,d)),!h)){!this.instanceLevels&&!this.loadingLevels&&this.load(this.loadLevels(),d);continue}let b={id:d,opaque:w,liquid:c.liquid,ocean:c.ocean,ssr:c.ssr,depthWrite:p.depthWrite,shadows:w&&!p.cameraMaterial,displaced:!!p.vertex,defaultMaterial:d===I,sort:c.sort,scene:c.scenePipeline,reflection:c.reflectionPipeline,motion:c.motion,display:c.displayPipeline,survey:c.survey,shadowVariants:c.shadowVariants,skin:o&&c.skin,uniform:c.uniform,layout:c.layout,maps:m,levels:h};r.push(b),p.reads&&!p.liquid&&!p.decal&&!p.transmission&&a.add(d)}e.sort((d,u)=>d.id-u.id);let l=d=>d.opaque?0:d.liquid&&!a.has(d.id)?1:2;r.sort((d,u)=>l(d)-l(u)||d.sort-u.sort||d.id-u.id);let f=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},g=[];if(n)for(let d of this.lutIds){let{view:u,sampler:c}=n.get({id:d,kind:"3d",srgb:!1});j(d)?.state==="ready"&&g.push({id:d,group:this.post.lutGroup(u,c)})}let v=this.effects?.assets(this.effectIds,n,d=>this.requestAsset(d),(d,u)=>this.load(d,u));return r.some(d=>d.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),I),{meshes:e,materials:r,skinned:!!o,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:f,luts:g,...this.depthOverlays,effects:v,computes:this.computes?.assets(this.computeIds,this.countBufferIds,n,d=>this.outputs?.view(d),(d,u)=>this.load(d,u)),cameraMaterials:s?.length?s:void 0,effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,occlusion:this.occlusion,ssr:this.ssr?.gpu,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(n),rayLighting:this.probesReady?this.lightProbes?.pipelines:void 0,sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,r=this.quality.antialias==="taa"?this.sceneFormat:this.outputFormat,i=e.displayLayers.get(r);if(!i){let s=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),n={srcFactor:"one",dstFactor:"one-minus-src-alpha"};i=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:s,entryPoint:"cover"},fragment:{module:s,entryPoint:"over",targets:[{format:r,blend:{color:n,alpha:n}}]}}).catch(o=>{throw e.displayLayers.delete(r),o}),e.displayLayers.set(r,i)}return Promise.all([i,this.world.nativeWorld?.(6,4)]).then(([s])=>{this.disposed||(this.displayLayer=s)}).catch(s=>{throw this.loadingDisplayLayer=void 0,s})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:Qe,maxBatches:this.maxBatches,frameStride:Je,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,sunShadow16:!0,positionOnlyShadows:!0,resolvedDepth:!0,hdr11:this.sceneFormat==="rg11b10ufloat",...this.nativeAssets()}}nativeTargets(e,r){return(!this.backing||this.size[0]!==e||this.size[1]!==r)&&(this.backing=this.post.createTargets(e,r,this.msaaCount),this.size=[e,r],this.computes&&this.outputs&&je(I)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}publishTargets(e,r,i,s){let n=this.backing,o=this.quality.antialias!=="taa";o&&this.displayLayer&&(r=s[0],i=s[1]),this.stretched=o&&(r!==s[0]||i!==s[1]),e(0,r,i,this.nativeTargets(...s)),n!==this.backing&&n?.dispose(),this.computes||this.outputs?.releaseRetired()}publishAssets(e){this.stretched&&this.displayLayer&&this.publishTargets(e,...this.size,this.size),e(6,this.nativeAssets()),this.outputs?.releaseRetired()}dispose(){this.disposed=!0,this.deviceCache.renderers.delete(this),this.unsubEvict(),this.unsubAsset(),ct(this.cameraMaterials?.variants),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())Fe(e,this.defaultAttrsBuffer);for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.ssr?.gpu.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{ut as Renderer,Te as SurfaceSlots,Wr as analyzeLightHook,Jr as asError,Vr as surfaceHasDerivatives,Dr as surfaceMinRoughness,bi as surfacePreservesRoughness};
