import H from"typegpu";import*as C from"typegpu/data";import{gpuDevice as bt}from"../../platform/gpuDevice.js";import{markUploaded as Fe,onAssetEvict as Pt,recordOf as W,release as xt,touchAsset as Ee}from"../assets.js";import{watchAssetReferences as St}from"../world.js";import{AmbientOcclusion as Lt,AreaLight as kt,Camera as ye,Cascades as Oe,ColorGrade as De,DepthOfField as Gt,DirectionalLight as Ve,meshStore as Mt,MotionBlur as Bt,OrthographicCamera as Ut,PerspectiveCamera as Ct,PlanarReflection as $t,PointLight as We,renderMaterial as st,ScreenSpaceReflections as J,Shadow as Y,ShadowBounds as Rt,SpotLight as Ne,standard as I,VolumetricFog as It,meshLods as zt}from"./components.js";import{Compute as Tt}from"./compute.js";import{Atmosphere as Le,LightProbes as ee,ReflectionProbe as ke,Skybox as Z}from"./environment.js";import{fogWGSL as qt}from"./fog.js";import{sceneHooks as At}from"./input.js";import{CLUSTER_COUNT as He,CLUSTER_X as se,CLUSTER_Y as we,CLUSTER_Z as Ft,clusterShader as Et}from"./lighting.js";import{lightingWGSL as re}from"./lightingWGSL.js";import{createOceanSurface as Ot,spectralSurface as Dt}from"./oceanSurface.js";import{maxHdr as Vt,PostStack as Wt,resolveHdrFormat as Nt}from"./post.js";import{resolveQuality as Ht}from"./quality.js";import{attributeStride as de,LightInput as jt,packVertexAttributes as _t,Surface as Ge,SurfaceInput as at,VertexInput as Xt,VertexOutput as Kt}from"./surface.js";import{textureStore as Yt}from"./texture.js";import{unrollLoops as Zt}from"./unrollLoops.js";import{billboardBit as Qt,entityIndexMask as Jt}from"./visibility.js";var er="rgba8unorm",je=256,_e=1024,tr=64,ae=268435456,rr=536870912,ir=196,be=[Tt,ee,J],sr=[Le,ke],ar=(t,e,r,i)=>{let s=i==="motion",n=i==="shadow"&&t.alpha!=="mask",a=!!(i&&(s||n)&&!t.vertex&&!t.particles&&!r),o=i==="shadow"||!i&&!t.shading,l=!i&&!t.shading;return`
${re.structs}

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
  ${a?"":`@location(1) normal: vec3f,
  @location(2) color: vec3f,
  @location(3) uv: vec2f,
  @location(4) custom: vec4f,
  @location(5) uv1: vec2f,
  @location(6) oneMinusAlpha: f32,`}
  ${r?.skinInputs??""}
  ${t.instances?.levels?"@location(9) slot: u32,":""}
}
${e?`var<private> particle: ${e};`:""}

${s&&a?`struct VertexOut {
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
  let e = entry & ${Jt}u;
  let capacity = u32(frame.renderParams.y);
  let p = vec3At(0u, e);
  let s = vec3At(capacity * 7u, e);
  var out: Placed;
  out.entity = e;
  out.flags = entry;
  if ((entry & ${Qt}u) != 0u) {
    let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
    let up = normalize(vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y));
    let facing = mat3x3f(right, up, cross(right, up));
    out.world = facing * (position * s) + p;
    ${a?"":"out.normal = normalize(facing * (normal / max(abs(s), vec3f(1e-5))));"}
    if (vertexHook || decalOutput) {
      out.local = position;
      out.transform = mat4x4f(vec4f(facing[0] * s.x, 0.0), vec4f(facing[1] * s.y, 0.0), vec4f(facing[2] * s.z, 0.0), vec4f(p, 1.0));
    }
    if (volumeOutput) { out.localEye = (transpose(facing) * (eyePosition() - p)) / s; }
    return out;
  }
  let q = vec4At(capacity * 3u, e);
  out.world = rotate(q, position * s) + p;
  ${a?"":"out.normal = normalize(rotate(q, normal / max(abs(s), vec3f(1e-5))));"}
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

${i==="shadow"?"":s&&a?`fn geometryVertex(in: VertexIn, instance: u32) -> VertexOut {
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

${o?n?`override shadowLayer: u32 = 0u;

fn shadowClip(clip: vec4f, skip: bool) -> vec4f {
  let dropped = skip${e?" || particle.positionSize.w <= 0.0":""};
  return select(clip, vec4f(2.0, 2.0, 2.0, 1.0), dropped);
}

@vertex fn shadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
  let placed = placeVertex(in, instance);
  let clip = frame.cascadeMats[shadowLayer] * vec4f(shadowPosition(in, placed), 1.0);
  return shadowClip(clip, (placed.flags & ${ae}u) != 0u);
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${ae}u) != 0u || (layers & frame.casterMask) == 0u;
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
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), (placed.flags & ${ae}u) != 0u));
}

@vertex fn atlasShadowMain(in: VertexIn, @builtin(instance_index) instance: u32) -> ShadowVertex {
  let placed = placeVertex(in, instance);
  let layerOffset = u32(frame.renderParams.y) * 10u + placed.entity * 2u;
  let layers = u32(current[layerOffset]) | (u32(current[layerOffset + 1u]) << 16u);
  let clip = atlasTiles[u32(frame.atlasParams.w)].viewProj * vec4f(shadowPosition(in, placed), 1.0);
  let skip = (placed.flags & ${ae}u) != 0u || (layers & frame.casterMask) == 0u;
  return shadowVertex(in, placed.entity, select(clip, vec4f(2.0, 2.0, 2.0, 1.0), skip));
}`:""}
`},ce=`let view = normalize(eyePosition() - in.world);
  let screen = (in.clip.xy - frame.viewportOrigin.xy) / max(vec2f(frame.clusterParams.w, frame.viewportParams.x), vec2f(1.0));
  let surf = evalSurface(in, n, view, screen);`;function nr(t,e){let r=t==="r32uint"?"vec4u":"vec4f";return`
@fragment fn ${e?"litMain":"unlitMain"}(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) ${r} {
  let n = normalize(in.normal)${e?" * select(-1.0, 1.0, front)":""};
  ${ce}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { discard; }
  return ${r}(surf.color);
}
`}var or=(t,e,r,i,s=!0,n=!0,a=!1,o=!1,l=!1,f=!1,g=!0,c=!0,p=!1,d=7,u=4)=>{let h=s?"discard; return vec4f(0.0);":"discard;";if(t.alpha==="multiply"&&t.shading==="lit"&&!t.liquid&&!t.ocean&&!(t.transmission??0))return`
@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${t.decal?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`:`let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`}
  ${ce}
  ${t.decal?`if (!decalHit.valid || surf.color.a <= 0.001) { ${h} }`:""}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${h} }
  return vec4f(surf.color.rgb * surf.color.a, surf.color.a);
}
`;let y=e??"";return!n&&y.includes("let hasMirror = mirror.w > 0.0;")&&(y=y.replace("let hasMirror = mirror.w > 0.0;","let hasMirror = false;")),!c&&y.includes("if (volumes > 1u && covered < 1.0)")&&(y=y.replaceAll("if (volumes > 1u && covered < 1.0)","if (false && covered < 1.0)")),`
${y}
${r??""}
${i??""}
${r?`fn shadeLight(albedo: vec3f, n: vec3f, v: vec3f, l: vec3f, color: vec3f, shadow: f32, roughness: f32, metalness: f32, world: vec3f) -> vec3f {
  ${t.light?"return userLight(LightInput(albedo, n, v, l, color, shadow, roughness, metalness, world));":a?`let ndv = max(dot(n, v), 0.0);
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

fn filteredSkyRing(dy: f32, a: f32, sinH: f32, c: f32, sinF: f32, invNorm: f32) -> vec3f {
  let center = skyWeight(dy);
  let by = sqrt(max(0.0, 1.0 - dy * dy));
  let sinHalf = by * sinH;
  let sFull = (0.8660254 * sinF) * by;
  let yA = dy * a;
  let yC = dy * c;
  let wInHalf = skyWeight(yA + 0.5 * sinHalf) + skyWeight(yA - 0.5 * sinHalf);
  let wInFull = skyWeight(yA + sinHalf) + skyWeight(yA - sinHalf);
  let wOutDiag = skyWeight(yC + sFull) + skyWeight(yC - sFull);
  let weights = center
    + (wInHalf * 2.0 + wInFull) * a
    + (wOutDiag * 2.0 + skyWeight(yC) * 2.0) * c;
  return skyColor(weights * invNorm);
}

fn filteredSky(d: vec3f, spread: f32) -> vec3f {
  ${e?`
  if (environment.skybox.w >= 1.0) {
    return environmentSky(d, vec3f(0.0), spread);
  }
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    return environmentSky(d, skyColor(skyWeight(d.y)), spread);
  }
  `:""}
  // double-angle identities halve trig calls on the symmetry-collapsed hexagon rings.
  let halfA = spread * 0.5;
  let a = cos(halfA);
  let sinH = sin(halfA);
  let c = 2.0 * a * a - 1.0;
  let sinF = 2.0 * sinH * a;
  return filteredSkyRing(d.y, a, sinH, c, sinF, 1.0 / (1.0 + 6.0 * (a + c)));
}

fn filteredSkyDiffuse(d: vec3f) -> vec3f {
  ${e?`
  if (environment.skybox.w >= 1.0) {
    return environmentSky(d, vec3f(0.0), 1.3);
  }
  if (environment.skybox.w > 0.0 || environment.rayleigh.w > 0.0) {
    return environmentSky(d, skyColor(skyWeight(d.y)), 1.3);
  }
  `:""}
  return filteredSkyRing(d.y, 0.7960838, 0.6051864, 0.26749883, 0.9635582, 0.13547387);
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
  f0: ${a?"f32":"vec3f"},
  df: ${a?"f32":"vec3f"},
  ${f?"":"a2: f32,"}
  ndv: f32,
  ${f?"":"gvRoot: f32,"}
  a2Scale: ${a?"f32":"vec3f"},
  diffBase: vec3f,
}

${a?`fn makeBrdfView(albedo: vec3f, f0: f32, f90: f32, ndvRaw: f32, a2In: f32, ab: vec2f) -> BrdfView {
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

${re.directionalShadows(d,u)}

fn clusterIndexFor(clipPos: vec4f, world: vec3f) -> u32 {
  let vz = frame.view[0].z * world.x + frame.view[1].z * world.y + frame.view[2].z * world.z + frame.view[3].z;
  let depth = max(-vz, frame.clusterParams.x);
  let near = max(frame.clusterParams.x, 0.001);
  let far = max(frame.clusterParams.y, near + 1.0);
  let zNorm = clamp((log2(depth) - log2(near)) / log2(far / near), 0.0, 0.9999);
  let cz = u32(zNorm * f32(${Ft}));
  let xy = max(clipPos.xy - frame.viewportOrigin.xy, vec2f(0));
  let cx = min(u32((xy.x / max(frame.clusterParams.w, 1.0)) * f32(${se})), ${se-1}u);
  let cy = min(u32((xy.y / max(frame.viewportParams.x, 1.0)) * f32(${we})), ${we-1}u);
  return cx + cy * ${se}u + cz * ${se*we}u;
}

@fragment fn litMain(inArg: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  ${t.decal?`let decalHit = projectDecal(inArg);
  let in = decalHit.vertex;
  var n = in.normal;`:`let in = inArg;
  var n = normalize(in.normal);
  if (!front) { n = -n; }`}
  ${ce}
  let sn = normalize(surf.normal);
  ${f?"":`let du = dpdx(sn);
  let dv = dpdy(sn);
  let normalKernel = min(0.3 * (dot(du, du) + dot(dv, dv)), 0.2);`}
  ${t.decal?`if (!decalHit.valid || surf.color.a <= 0.001) { ${h} }`:""}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { ${h} }
  ${p?`if (surf.color.a <= 0.0) { ${h} }`:""}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${h} }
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
  let metalness = ${a?"0.0":"clamp(surf.metalness, 0.0, 1.0)"};
  let receivesShadow = (in.entityFlags & ${rr}u) == 0u;

  let reflDir = reflect(-view, sn);
  let hemiColor = select(
    frame.ambient.rgb,
    mix(frame.skyGround.rgb, frame.skyZenith.rgb, sn.y * 0.5 + 0.5) * frame.ambient.rgb,
    frame.viewportParams.w > 0.5,
  );
  var radiance = albedo * ${a?"":"(1.0 - metalness * 0.85) * "}hemiColor * (frame.ambient.w / PI)${o?"":" * surf.occlusion"};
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
  ${a?`let f0 = matUniform.response.x;
  let f90 = matUniform.response.z;
  ${t.light?"":"let brdfView = makeBrdfView(albedo, f0, f90, ndv, a2, ab);"}`:`let f0 = mix(vec3f(matUniform.response.x), albedo, metalness);
  let f90 = mix(matUniform.response.z, 1.0, metalness);
  ${t.light?"":"let brdfView = makeBrdfView(albedo, f0, f90, ndv, a2, metalness, ab);"}`}

  if (frame.displayParams.y + frame.displayParams.z + covered${i?" + ssrFrame.params.x":""} > 0.0) {
    ${a?`let fssEss = f0 * ab.x + ab.y * f90;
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
    let diffOcc = ${o?"matUniform.response.y":"surf.occlusion * matUniform.response.y"};
    let specOcc = ${o?"(horizon * horizon) * matUniform.response.y":"specularOcclusion(ndv, surf.occlusion, roughness) * (horizon * horizon) * matUniform.response.y"};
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
      let coatOcc = ${o?"matUniform.response.y":"specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y"};
      coated += coatSpec * coatOcc;
    }`:`let envSpec = reflectionLight(in, reflDir, sn, view, roughness, reflected);
    radiance += kD * envDiff * diffOcc + (fssEss * envSpec + fmsEms * envDiff) * specOcc;
    if (coat > 0.0) {
      let coatRefl = reflect(-view, n);
      let coatOcc = ${o?"matUniform.response.y":"specularOcclusion(max(dot(n, view), 0.0), surf.occlusion, coatRoughness) * matUniform.response.y"};
      coated += reflectionLight(in, coatRefl, n, view, coatRoughness, reflected) * coatOcc;
    }`}
  }

  let dirCount = u32(frame.renderParams.z);
  for (var i = 0u; i < dirCount; i++) {
    let dl = frame.dirLights[i];
    let l = dl.dirIlluminance.xyz;
    ${t.light?"if (dl.dirIlluminance.w <= 0.0) { continue; }":"if (dl.dirIlluminance.w <= 0.0 || (dot(sn, l) <= 0.0 && (coat <= 0.0 || dot(n, l) <= 0.0))) { continue; }"}
    var shadow = 1.0;
    if (i == 0u && receivesShadow) {
      shadow = sampleDirectionalShadow(in.world, sn);
    }
    let color = dl.colorAngular.rgb * dl.dirIlluminance.w;
    ${t.light?`radiance += userLight(LightInput(albedo, sn, view, l, color, shadow, roughness, metalness, in.world));
    if (coat > 0.0 && shadow > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, color * shadow); }`:`if (shadow > 0.0) {
      let lux = color * shadow;
      radiance += evalBrdf(brdfView, sn, view, l, lux);
      if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, lux); }
    }`}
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
      ${t.light?"":"if (dot(sn, toL) <= 0.0 && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }"}
      let ci = light.colorIntensity;
      if (ci.w <= 0.0) { continue; }
      let safeSq = max(distSq, 1e-4);
      let l = toL * inverseSqrt(safeSq);
      let kind = light.outerKindShadowLayers.y;
      var spot = 1.0;
      if (kind == 1u) {
        let cosAngle = dot(-l, light.dirInner.xyz);
        let outerCos = bitcast<f32>(light.outerKindShadowLayers.x);
        spot = smoothstep(outerCos, light.dirInner.w, cosAngle);
        if (spot <= 0.0) { continue; }
      }`:`let pr = lights[li].posRange;
      let toL = pr.xyz - in.world;
      let distSq = dot(toL, toL);
      let rangeSq = pr.w * pr.w;
      if (distSq >= rangeSq) { continue; }
      ${t.light?"":"if (dot(sn, toL) <= 0.0 && (coat <= 0.0 || dot(n, toL) <= 0.0)) { continue; }"}
      let ci = lights[li].colorIntensity;
      if (ci.w <= 0.0) { continue; }
      let safeSq = max(distSq, 1e-4);
      let l = toL * inverseSqrt(safeSq);
      let kind = lights[li].outerKindShadowLayers.y;
      var spot = 1.0;
      if (kind == 1u) {
        let di = lights[li].dirInner;
        let cosAngle = dot(-l, di.xyz);
        let outerCos = bitcast<f32>(lights[li].outerKindShadowLayers.x);
        spot = smoothstep(outerCos, di.w, cosAngle);
        if (spot <= 0.0) { continue; }
      }`}
      let r2 = safeSq / rangeSq;
      let win = clamp(1.0 - r2 * r2, 0.0, 1.0);
      let atten = (win * win) / (distSq + 0.01);
      ${g?`var shadow = 1.0;
      let shadowSlot = ${r?"light":"lights[li]"}.outerKindShadowLayers.z;
      if (shadowSlot > 0u && receivesShadow) {
        let tileIdx = select(shadowSlot - 1u + cubeFaceIndex(-l), shadowSlot - 1u, kind == 1u);
        shadow = sampleAtlasShadow(tileIdx, in.world, sn);
      }`:"let shadow = 1.0;"}
      let color = ci.rgb * (ci.w / (4.0 * PI)) * atten * spot;
      ${t.light?`radiance += userLight(LightInput(albedo, sn, view, l, color, shadow, roughness, metalness, in.world));
      if (coat > 0.0 && shadow > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, color * shadow); }`:`if (shadow > 0.0) {
        let lux = color * shadow;
        radiance += evalBrdf(brdfView, sn, view, l, lux);
        if (coat > 0.0) { coated += coatSpecular(n, view, l, coatRoughness, lux); }
      }`}
    }
  }

  if (coat > 0.0) {
    let fc = coat * fresnelSchlick(max(dot(n, view), 0.0), vec3f(0.04)).x;
    radiance = radiance * (1.0 - fc) + coated * fc;
  }
  radiance += surf.emissive * frame.displayParams.x + albedo * in.emissive * frame.displayParams.x;
  return blendColor(shade(radiance, surf.color.a, in, sn, view));
}
`},nt=`
${qt}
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
`,lr=(t,e=!0,r=!0,i=!1,s=!1,n=!1)=>{let a=r?"discard; return vec4f(0.0);":"discard;";return`
${nt}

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
  ${i?"":`${ce}
  ${t?`if (!decalHit.valid || surf.color.a <= 0.001) { ${a} }`:""}
  if (alphaMask && surf.color.a < matUniform.emissive.w) { ${a} }
  ${s?`if (surf.color.a <= 0.0) { ${a} }`:""}
  if (reflectionPass && in.world.y < frame.skyGround.w) { ${a} }
  ${n?"return vec4f(surf.color.rgb * surf.color.a, surf.color.a);":`let scale = frame.displayParams.x;
  return blendColor(shade((surf.color.rgb * (1.0 + in.emissive) + surf.emissive) * scale, surf.color.a, in, surf.normal, view));`}`}
}`:""}
`},ot=`
@vertex fn depthClearVertex(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  return vec4f(p, 1.0, 1.0);
}
`,cr=`
${re.structs}
@group(0) @binding(0) var<uniform> frame: Frame;
${ot}
@fragment fn cameraClear() -> @location(0) vec4f { return frame.clearColor; }
`,lt=t=>`
${ot}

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
    rgb = mix(rgb, fogRadianceFor(ray), air * (1.0 - smoothstep(-0.02, 0.28, ray.y)));
  }
  let opacity = select(1.0, 0.0, reflectionPass);
  return vec4f(rgb, opacity);
}
`;function ur(t,e){return`
${re.structs}
@group(0) @binding(0) var<uniform> frame: Frame;
const reflectionPass: bool = ${t};
fn eyePosition() -> vec3f {
  var eye = frame.camera.xyz;
  if (reflectionPass) { eye.y = 2.0 * frame.skyGround.w - eye.y; }
  return eye;
}
${e??""}
${nt}
${lt(e)}
`}var dr=`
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
`,fr=`
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  return vec4f(finish(rgb, in.world), alpha);
}
`,pr=t=>`
@group(3) @binding(2) var opaqueColor: texture_2d<f32>;
@group(3) @binding(3) var opaqueDepth: texture_depth_${t?"multisampled_":""}2d;

fn viewDepth(z: f32) -> f32 {
  let near = frame.clusterParams.x;
  let far = frame.clusterParams.y;
  return (near * far) / max(far - z * (far - near), 0.0001);
}
`,hr=`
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
`,mr=`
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
`,Pe={volume:H.fn([C.vec4f,C.vec3f,C.vec3f,C.f32],C.vec4f)`(c, p, r, t) { return c; }`,liquid:H.fn([C.vec4f,C.vec3f,C.vec3f,C.vec3f,C.f32,C.f32],C.vec4f)`(c, w, n, v, t, d) { return c; }`,ocean:H.fn([C.vec3f,C.f32],C.vec3f)`(w, t) { return vec3f(0.0); }`},ct=H.fn([at],Ge)`(input) {
  return Surface(input.color, input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({Surface:Ge}),Xe=new Map,vr=1,Ke=new WeakMap;function A(t){let e=Ke.get(t);return e===void 0&&(e=vr++,Ke.set(t,e)),e}var Ye=new WeakMap;function $e(t){if(!t)return"";let e=Ye.get(t);return e===void 0&&(e=H.resolve([t],{names:"random"}),Ye.set(t,e)),e}var Re=t=>t.replace(/\/\*[\s\S]*?\*\/|\/\/[^\n]*/g,""),Me=t=>t?/\b(?:dpdx|dpdy|fwidth)(?:Coarse|Fine)?\s*\(|\btextureSample(?:Bias|Compare)?\s*\(/.test(Re($e(t))):!1;function ut(t){let e=[],r=0,i=0;for(let s=0;s<t.length;s++){let n=t[s];n==="("||n==="["||n==="{"?r++:n===")"||n==="]"||n==="}"?r--:n===","&&r===0&&(e.push(t.slice(i,s).trim()),i=s+1)}return e.push(t.slice(i).trim()),e}var U=[-1/0,1/0],ne={minRoughness:()=>0,preservesInput:!1,zeroMetalness:!1,preservesMetalness:!1,unitOcclusion:!1,preservesOcclusion:!1},gr={minRoughness:t=>Math.max(0,Math.min(1,t)),preservesInput:!0,zeroMetalness:!1,preservesMetalness:!0,unitOcclusion:!1,preservesOcclusion:!0},yr=new WeakMap,wr=new WeakMap;function Be(t){let e=t.match(/^(?:(\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?[fh]?)$/);if(!e)return;let r=Number(e[1]);return Number.isFinite(r)?r:void 0}function R(t,e){return Number.isNaN(t)||Number.isNaN(e)||t>e?U:[t,e]}function ue(t,e){return R(t[0]+e[0],t[1]+e[1])}function Ie(t,e){return R(t[0]-e[1],t[1]-e[0])}function Ze(t){return R(-t[1],-t[0])}function X(t,e){if((!Number.isFinite(t[0])||!Number.isFinite(t[1]))&&(e[0]===0||e[1]===0||e[0]<0&&e[1]>0)||(!Number.isFinite(e[0])||!Number.isFinite(e[1]))&&(t[0]===0||t[1]===0||t[0]<0&&t[1]>0))return U;let r=t[0]*e[0],i=t[0]*e[1],s=t[1]*e[0],n=t[1]*e[1];return R(Math.min(r,i,s,n),Math.max(r,i,s,n))}function dt(t,e){return e[0]>0||e[1]<0?X(t,[1/e[1],1/e[0]]):U}function ze(t,e){return R(Math.min(t[0],e[0]),Math.max(t[1],e[1]))}function Qe(t,e,r){return e[1]<=r[0]?R(Math.max(e[0],Math.min(r[1],t[0])),Math.min(r[1],Math.max(e[0],t[1]))):e[0]<=r[1]?R(Math.min(e[0],r[0]),Math.max(e[1],r[1])):U}function br(t,e,r){return r[0]>=0&&r[1]<=1?r[0]===r[1]?ue(X(t,[1-r[0],1-r[0]]),X(e,r)):R(Math.min(t[0],e[0]),Math.max(t[1],e[1])):ue(t,X(Ie(e,t),r))}function K(t){let e=t.trim();for(;e.startsWith("(")&&e.endsWith(")");){let r=0,i=!0;for(let s=0;s<e.length-1;s++)if(e[s]==="(")r++;else if(e[s]===")"&&(r--,r===0)){i=!1;break}if(!i)break;e=e.slice(1,-1).trim()}return e}function N(t,e,r,i){let s=0;for(let n=e;n<t.length;n++){let a=t[n];if(a===r)s++;else if(a===i&&(s--,s===0))return n}return-1}function Je(t,e){let r=0,i=0;for(let s=t.length-1;s>=0;s--){let n=t[s];if(n===")")r++;else if(n==="(")r--;else if(n==="]")i++;else if(n==="[")i--;else if(r===0&&i===0&&e.includes(n)){let a=s-1;for(;a>=0&&/\s/.test(t[a]);)a--;if(a<0)continue;let o=t[a];if("(,[+-*/?:=<>!&|".includes(o)||(n==="+"||n==="-")&&(o==="e"||o==="E")&&a>0&&/\d/.test(t[a-1]))continue;return s}}return-1}function T(t,e,r,i,s,n=!1,a=0){if(a>32)return U;let o=K(t);if(!o)return U;if(o===i)return[s,s];let l=Je(o,"+-");if(l>0){let d=K(o.slice(0,l)),u=K(o.slice(l+1));if(o[l]==="-"&&(/^\w+$/.test(d)&&/^\w+$/.test(u)&&e.has(`@floor:${u}:${d}`)||u===`floor(${d})`))return[0,1];let h=T(d,e,r,i,s,n,a+1),y=T(u,e,r,i,s,n,a+1);return o[l]==="+"?ue(h,y):Ie(h,y)}let f=Je(o,"*/");if(f>0){let d=T(o.slice(0,f),e,r,i,s,n,a+1),u=T(o.slice(f+1),e,r,i,s,n,a+1);return o[f]==="*"?X(d,u):dt(d,u)}if(o[0]==="-")return Ze(T(o.slice(1),e,r,i,s,n,a+1));if(o[0]==="+")return T(o.slice(1),e,r,i,s,n,a+1);let g=Be(o);if(g!==void 0)return[g,g];if(/^\w+$/.test(o))return e.get(o)??U;let c=o.match(/^(\w+(?:\.\w+)?)\.[xyz]$/);if(c&&(e.get(`@unit:${c[1]}`)!==void 0||c[1]===`${i.slice(0,-10)}.normal`||c[1]===`${i.slice(0,-10)}.view`))return[-1,1];if(n){let d=o.match(/^(?:textureSample(?:Level|Bias)?|textureLoad)\s*\(/);if(d){let u=N(o,d[0].length-1,"(",")");if(u>0&&/^(?:\.[rgbaxyzw])?$/.test(o.slice(u+1).trim()))return[0,1]}}let p=o.match(/^(\w+)\s*\(/);if(p&&N(o,p[0].length-1,"(",")")===o.length-1){let d=p[1],u=ut(o.slice(p[0].length,-1)),h=v=>T(u[v],e,r,i,s,n,a+1);if(d==="f32"&&u.length===1)return h(0);if((d==="sin"||d==="cos")&&u.length===1)return[-1,1];if(d==="fract"&&u.length===1)return[0,1];if(d==="smoothstep"&&u.length===3)return[0,1];if(d==="step"&&u.length===2)return[0,1];if(d==="saturate"&&u.length===1)return Qe(h(0),[0,0],[1,1]);if(d==="abs"&&u.length===1){let v=h(0);return v[0]>=0?v:v[1]<=0?Ze(v):R(0,Math.max(-v[0],v[1]))}if(d==="sqrt"&&u.length===1){let v=h(0);return v[0]>=0?R(Math.sqrt(v[0]),Math.sqrt(v[1])):U}if(d==="floor"&&u.length===1){let v=h(0);return R(Math.floor(v[0]),Math.floor(v[1]))}if(d==="ceil"&&u.length===1){let v=h(0);return R(Math.ceil(v[0]),Math.ceil(v[1]))}if(d==="round"&&u.length===1){let v=h(0);return R(Math.round(v[0]),Math.round(v[1]))}if(d==="clamp"&&u.length===3)return Qe(h(0),h(1),h(2));if(d==="min"&&u.length===2){let v=h(0),m=h(1);return R(Math.min(v[0],m[0]),Math.min(v[1],m[1]))}if(d==="max"&&u.length===2){let v=h(0),m=h(1);return R(Math.max(v[0],m[0]),Math.max(v[1],m[1]))}if(d==="select"&&u.length===3)return ze(h(0),h(1));if(d==="mix"&&u.length===3)return br(h(0),h(1),h(2));if(d==="pow"&&u.length===2){let v=h(0),m=h(1);return v[0]>=0&&Number.isFinite(m[0])&&m[0]===m[1]&&m[0]>0?R(v[0]**m[0],v[1]**m[0]):U}let y=r.get(d);if(y)return y}return U}function oe(t,e){for(let r of t.matchAll(/\b(\w+)\s*(?:[+\-*/%&|^]?=(?!=)|\+\+|--)/g))e.set(r[1],U),e.delete(`@unit:${r[1]}`);for(let r of t.matchAll(/&\s*(\w+)\b/g))e.set(r[1],U),e.delete(`@unit:${r[1]}`)}function Pr(t){let e=new Map,r=new Set;for(let i of t)for(let s of i.keys())r.add(s);for(let i of r){let s;for(let n of t){let a=n.get(i)??U;s=s?ze(s,a):a}e.set(i,s??U)}return e}function te(t,e,r,i,s,n,a=!1){let o=0,l=t.length,f=()=>{for(;o<l&&(/\s/.test(t[o])||t[o]===";");)o++},g=c=>t.startsWith(c,o)&&(o+c.length>=l||!/\w/.test(t[o+c.length]));for(;;){if(f(),o>=l)return!1;if(t[o]==="{"){let m=N(t,o,"{","}");if(m<0)return!1;let x=new Map(e),k=te(t.slice(o+1,m),x,r,i,s,n,a);for(let S of e.keys())x.has(S)&&e.set(S,x.get(S));if(o=m+1,k)return!0;continue}if(g("if")){let m=[],x,k=!0;for(;;){let G=o+2,w=(()=>{let P=G,M=0;for(;P<l;){let $=t[P];if($==="(")M++;else if($===")")M--;else if($==="{"&&M===0)return P;P++}return-1})();if(w<0){k=!1;break}let L=N(t,w,"{","}");if(L<0){k=!1;break}for(m.push({cond:t.slice(G,w),body:t.slice(w+1,L)}),o=L+1;o<l&&/\s/.test(t[o]);)o++;if(!g("else"))break;for(o+=4;o<l&&/\s/.test(t[o]);)o++;if(!g("if")){if(t[o]==="{"){let P=N(t,o,"{","}");if(P<0){k=!1;break}x=t.slice(o+1,P),o=P+1}else k=!1;break}}if(!k)return oe(t.slice(o),e),!1;let S=[],b=new Map(e);for(let G of m){oe(G.cond,b);let w=new Map(b);te(G.body,w,r,i,s,n,a)||S.push(w)}if(x!==void 0){let G=new Map(b);te(x,G,r,i,s,n,a)||S.push(G)}else S.push(b);if(!S.length)return!0;let B=Pr(S);for(let G of e.keys())e.set(G,B.get(G)??U);continue}if(g("for")||g("while")||g("loop")||g("switch")){let m=o,x=0;for(;m<l;){let b=t[m];if(b==="(")x++;else if(b===")")x--;else if(b==="{"&&x===0)break;m++}let k=m<l?N(t,m,"{","}"):-1;if(k<0)return oe(t.slice(o),e),!1;let S=t.slice(o,k+1);oe(S,e);for(let b of S.matchAll(/\breturn\s+([^;]+);/g))n(b[1].trim(),e);o=k+1;continue}let c=o,p=0,d=0;for(;c<l;){let m=t[c];if(m==="(")p++;else if(m===")")p--;else if(m==="{")d++;else if(m==="}")d--;else if(m===";"&&p===0&&d===0)break;c++}let u=t.slice(o,c).trim();if(o=c+1,!u)continue;for(let m of u.matchAll(/&\s*(\w+)\b/g))e.set(m[1],U);if(/^return\b/.test(u))return n(u.slice(6).trim(),e),!0;if(u==="discard")return!0;let h=u.match(/^(?:let|var|const)\s+(\w+)(?:\s*:\s*[^=]+)?(?:\s*=\s*([\s\S]+))?$/);if(h){let m=h[2],x=m?K(m):"",k=i?i.slice(0,-10):"";if(k.length>0&&(x===`${k}.normal`||x===`${k}.view`))e.set(`@unit:${h[1]}`,[-1,1]),e.set(h[1],U);else{e.delete(`@unit:${h[1]}`);let b=x.match(/^floor\(\s*(\w+)\s*\)$/);b&&e.set(`@floor:${h[1]}:${b[1]}`,[0,1]),e.set(h[1],m?T(m,e,r,i,s,a):U)}continue}let y=u.match(/^(\w+)\s*([+\-*/])?=(?!=)\s*([\s\S]+)$/);if(y){let m=y[1];e.delete(`@unit:${m}`);let x=y[2],k=T(y[3],e,r,i,s,a),S=e.get(m)??U;e.set(m,x==="+"?ue(S,k):x==="-"?Ie(S,k):x==="*"?X(S,k):x==="/"?dt(S,k):k);continue}let v=u.match(/^(\w+)\s*(?:\+\+|--)$/);v&&e.set(v[1],U)}}function xr(t,e=!1){let r=new Map,i=/\bfn\s+(\w+)\s*\([^)]*\)\s*->\s*f32\s*\{/g,s;for(;(s=i.exec(t))!==null;){let n=s[1],a=s.index+s[0].length-1,o=N(t,a,"{","}");if(o<0)continue;let l;te(t.slice(a+1,o),new Map,r,"",0,(f,g)=>{let c=T(f,g,r,"",0,e);l=l?ze(l,c):c},e),l&&(Number.isFinite(l[0])||Number.isFinite(l[1]))&&r.set(n,l),i.lastIndex=o+1}return r}function fe(t,e,r=!1){if(!t)return gr;let i=r?wr:yr,s=i.get(t);if(s)return s;let n=e?.config?H.resolve([t],{names:"random",config:e.config}):$e(t),a=Lr(Re(n),r);return i.set(t,a),a}function Zr(t){return fe(t).preservesInput}function Sr(t,e,r,i=!1){return fe(t,r,i).minRoughness(e)}function Lr(t,e=!1){let r=t.lastIndexOf("fn ");if(r<0)return ne;let i=t.slice(r).match(/^fn\s+\w+\s*\(\s*(\w+)\s*:\s*\w+\s*\)\s*->\s*(\w+)\s*\{/);if(!i)return ne;let[,s,n]=i,a=r+i[0].length,o=t.lastIndexOf("}");if(o<=a)return ne;let l=t.slice(a,o),f=xr(t.slice(0,r),e),g=`${s}.roughness`,c=`${s}.metalness`,p=`${s}.occlusion`,d=!0,u=!1,h=!0,y=!0,v=!0,m=!0,x=(w,L)=>{let P=1,M=0;return te(l,new Map,f,g,w,($,F)=>{M++;let z=$.match(/^(\w+)\s*\(([\s\S]*)\)$/);if(!z||z[1]!==n){d=!1,P=0;return}let q=ut(z[2]);if(q.length!==6){d=!1,P=0;return}let E=T(q[2],F,f,g,w,e),j=Number.isFinite(E[0])?Math.max(0,Math.min(1,E[0])):0;if(j<P&&(P=j),L){let O=K(q[3]),D=Be(O);D!==0&&(h=!1),O!==c&&D!==0&&(y=!1);let ie=K(q[5]),_=Be(ie);(_===void 0||_<1)&&(v=!1),ie!==p&&(_===void 0||_<1)&&(m=!1)}},e),L&&(u=M>0),M>0&&d?P:0},k=x(0,!0);if(!u||!d)return ne;let S=x(.5,!1),b=x(1,!1),B=k<1&&S>=.5&&b>=1,G=new Map([[0,k],[.5,S],[1,b]]);return{minRoughness:w=>{let L=Math.max(0,Math.min(1,w)),P=G.get(L);if(P!==void 0)return P;let M=x(L,!1);return G.size<32&&G.set(L,M),M},preservesInput:B,zeroMetalness:h,preservesMetalness:y,unitOcclusion:v,preservesOcclusion:m}}function kr(t){if(!t.textures?.length)return!0;for(let e of t.textures){let r=Yt.get(e.texture);if(!r||r.options.format&&r.options.format!=="rgba8unorm")return!1}return!0}function pe(t,e){return t.ormTexture?0:t.surface?!e&&(t.textures?.length||t.buffers?.length||t.particles)?0:Sr(t.surface,t.roughness,e,kr(t)):t.roughness}function ft(t,e){return pe(t,e)<.62||t.clearcoat>0&&t.clearcoatRoughness<.62}function pt(t,e){if(t.surface&&!e&&(t.textures?.length||t.buffers?.length||t.particles))return!1;let r=fe(t.surface,e);return r.zeroMetalness?!0:r.preservesMetalness&&!(t.metalness>0)&&!t.ormTexture}function Gr(t,e,r){if(t.surface&&!e&&(t.textures?.length||t.buffers?.length||t.particles))return!1;let i=!t.ormTexture&&!t.gltf?.occlusion,s=n=>{let a=fe(n,e);return a.unitOcclusion||i&&a.preservesOcclusion};return r?s(r.first)&&(!r.second||s(r.second)):s(t.surface)}function ht(t,e){return!t.clearcoat&&pe(t,e)>=.9014}function mt(t,e){return!t.clearcoat&&pe(t,e)>=1}var Ue=class extends WeakMap{byLight=new Map;collect(e){let r=[],i=new Map;for(let s of e){if(W(s)?.kind!=="material")continue;let n=st(s);if(!n)continue;r.push({id:s,asset:n});let a=n.value;if(this.has(a)||a.shading!=="lit"||a.alpha!=="opaque"||!a.depthWrite||!a.tonemapped||a.transmission>0||a.cameraMaterial||a.volume||a.liquid||a.ocean||a.decal||a.vertex||a.instances||a.particles||le(a))continue;let o=this.byLight.get(a.light);o||this.byLight.set(a.light,o=new Map);let l=$e(a.surface),f=/\bdiscard\s*;/.test(Re(l)),g=!ft(a),c=pt(a),p=g&&ht(a),d=p&&mt(a),u=Number(a.doubleSided)+(a.clearcoat?2:0)+(f?4:0)+(g?8:0)+(c?16:0)+(p?32:0)+(d?64:0),h=`${u}\0${l}`,y=o.get(h);if(!y){let v=i.get(a.light);v||i.set(a.light,v=[]);let m=v[u],x=a.surface??ct;m?(m.second=x,v[u]=void 0,y={pair:m,index:1}):(y={pair:{first:x},index:0},v[u]=y.pair),o.set(h,y)}this.set(a,y)}return r}},et=new WeakMap;function vt(){let t=GPUShaderStage.FRAGMENT;return[{binding:0,visibility:t,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:1,visibility:t,sampler:{type:"comparison"}},{binding:2,visibility:t,texture:{sampleType:"depth"}},{binding:3,visibility:t|GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}function Mr(t){let e=et.get(t);if(e)return e;let r=GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,i=t.createBindGroupLayout({entries:[{binding:0,visibility:r,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:ir*4}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:4,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:5,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:6,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}},{binding:7,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"read-only-storage"}}]}),s=t.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:r,buffer:{type:"uniform"}}]}),n=t.createBindGroupLayout({entries:vt()}),a=t.createBindGroupLayout({entries:[{binding:3,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),o=t.createPipelineLayout({bindGroupLayouts:[i,s,n]}),l=t.createPipelineLayout({bindGroupLayouts:[i,s]}),f=t.createPipelineLayout({bindGroupLayouts:[i,s,a]}),g=t.createPipelineLayout({bindGroupLayouts:[i]}),c=t.createSampler({minFilter:"linear",magFilter:"linear"}),p=t.createSampler({compare:"less",magFilter:"linear",minFilter:"linear"}),d=t.createBuffer({size:de*65536,usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),u={renderers:new Set,surfaces:new Ue,shaderModules:new Map,sharedLayout:i,batchLayout:s,shadowLayout:n,atlasTileReadLayout:a,materialLayout:o,dirShadowLayout:l,atlasShadowLayout:f,clearLayout:g,reflectionSampler:c,shadowSampler:p,defaultAttrsBuffer:d,liquidBindings:new Map,texturedLayouts:new Map,pipelineLayouts:new Map,pipelines:new Map,pendingPipelines:new Map,compiling:[],coreMsaa:new Map,coreSky:new Map,reflectionSky:new Map,displayLayers:new Map};return t.lost.then(h=>{if(h.reason!=="destroyed")for(let y of u.renderers)y.onError(new Error(`WebGPU device lost: ${h.message}`))}),et.set(t,u),u}function Q(t,{pass:e,reflectionBound:r=!1,reflect:i=!1,multisampled:s=!0,maps:n,skin:a,liquidShade:o="",environment:l,areaLight:f,survey:g="",ssr:c,probeMirror:p=!0,dielectric:d=!1,unitOcclusion:u=!1,matteSpread:h=!1,fullRough:y=!1,localShadows:v=!0,multiProbeVolumes:m=!0,dirShadowMask:x=7,dirShadowCascades:k=4,display:S=!1,pair:b}={}){if(e){let{vertex:V,particles:ve,instances:ge}=t;t={vertex:V,particles:ve,instances:ge,alpha:e==="shadow"&&t.alpha==="mask"?"mask":void 0}}let B=!!t.ocean,G=!!t.decal,w=!!t.liquid||(t.transmission??0)>0||G,L=t.particles&&n?n.maps.length-1:-1,P=L<0?void 0:`particle = data${L}[instance];${t.particles?.placement}`,M=b?.first??t.surface,$=e==="shadow"&&t.alpha!=="mask",F=!!(e&&(e==="motion"||$)&&!t.vertex&&!t.particles&&!a),z=e==="shadow"||!e&&!t.shading,q=e==="shadow"&&t.alpha==="mask"||!e&&!t.shading,E=`
// a uniform discard condition would disable early depth rejection even on opaque surfaces.
const alphaMask: bool = ${t.alpha==="mask"};
const reflectionPass: bool = ${i};
const generatedBatch: bool = ${!!(t.instances||t.particles)};
const vertexHook: bool = ${!!t.vertex};
const volumeOutput: bool = ${!!t.volume};
const decalOutput: bool = ${!!t.decal};
${ar(t,L<0?void 0:`Element${L}`,a,e)}
fn placeVertex(in: VertexIn, instance: u32) -> Placed {
  ${a?"let local = skinVertex(in, instance);":""}
  ${(a&&P?P.replaceAll("in.position","local.position").replaceAll("in.normal","local.normal"):P)??(t.instances?F?`
  let m = instancePlacement(${t.instances.levels?"in.slot":"instance"});
  return place((m * vec4f(in.position, 1.0)).xyz, vec3f(0.0, 1.0, 0.0), instance);
`:`
  let m = instancePlacement(${t.instances.levels?"in.slot":"instance"});
  let a = m[0].xyz;
  let b = m[1].xyz;
  let c = m[2].xyz;
  let cofactors = mat3x3f(cross(b, c), cross(c, a), cross(a, b));
  let normal = normalize(cofactors * ${a?"local.normal":"in.normal"} * sign(dot(a, cofactors[0])));
  var placed = place((m * vec4f(${a?"local.position":"in.position"}, 1.0)).xyz, normal, instance);
  if (vertexHook || decalOutput) {
    placed.local = ${a?"local.position":"in.position"};
    placed.transform = placed.transform * m;
  }
  return placed;
`:F?"return place(in.position, vec3f(0.0, 1.0, 0.0), instance);":`return place(${a?"local.position, local.normal":"in.position, in.normal"}, instance);`)}
}
${n?.declarations??""}
${F?"":`fn materialVertex(in: VertexIn, placed: Placed, custom: vec4f) -> VertexOutput {
  return ${t.vertex?"userVertex(VertexInput(placed.world, placed.normal, placed.local, placed.transform, in.uv, in.custom, custom, frame.camera.w))":"VertexOutput(placed.world, placed.normal, in.custom)"};
}`}
${z?`fn shadowPosition(in: VertexIn, placed: Placed) -> vec3f {
  return ${t.vertex?"materialVertex(in, placed, instanceCustom(placed.entity)).world":"placed.world"};
}`:""}
${q?`@fragment fn shadowMask(in: ShadowVertex) {
  if (${n?.alpha??"in.alpha"} < matUniform.emissive.w) { discard; }
}`:""}
${e==="shadow"?"":B&&r&&Dt||"fn spectralDisplace(world: vec3f) -> vec3f { return world; }"}
`,j=t.shading!=="unlit"||t.cameraMaterial||w&&!G,O=t.cameraMaterial,D=(t.alpha==="blend"||t.alpha==="premultiplied")&&!w&&!t.depthWrite,ie=!B&&!Me(t.light),_=e?"":O?.format&&!O.code?nr(O.format,t.shading==="lit"):`
${j?or(t,l,f,c,ie,p,d,u,h,y,v,m,D,x,k):""}
${lr(t.decal,t.shading!=="lit",!B,!!t.volume,D,t.alpha==="multiply")}
${!t.shading||B?lt(l):""}
fn blendColor(color: vec4f) -> vec4f {
  ${S?`// display colour: exposed, clamped and sRGB-encoded for the display layer, skipping tone mapping and grading
  let exposed = clamp(color.rgb / frame.displayParams.x, vec3f(0.0), vec3f(1.0));
  let rgb = select(1.055 * pow(exposed, vec3f(1.0 / 2.4)) - 0.055, exposed * 12.92, exposed <= vec3f(0.0031308));`:`let rgb = clamp(color.rgb, vec3f(0.0), vec3f(${Vt}.0));`}
  return ${t.alpha==="premultiplied"?"vec4f(rgb * color.a, color.a)":"vec4f(rgb, color.a)"};
}
${r?dr:""}
${r&&w?pr(s):""}
${r&&w&&!G?B?mr:t.liquid?o:hr:fr}
`,wt=`
${n?.normalFunction??""}
fn evalSurface(in: VertexOut, n: vec3f, view: vec3f, screen: vec2f) -> Surface {
  ${n?.orm??"let orm = vec3f(1.0);"}
  let input = SurfaceInput(
    ${n?.color??"in.color"}, in.world, in.local, ${n?.normal??"n"}, n, view, in.uv, in.custom,
    frame.camera.w, matUniform.pbr.x * orm.g, matUniform.pbr.y * orm.b,
    screen, in.instanceCustom, ${n?.emission??"matUniform.emissive.rgb"}, ${n?.occlusion??"1.0"}
  );
  ${b?.second?"if (matUniform.pbr.z == 1.0) { return secondSurface(input); }":""}
  return userSurface(input);
}
`,he=e?E:`
${E}
${_}
${wt}
${g}
`,Te=[t.vertex,t.instances?.place,t.volume,t.liquid,t.ocean,M,b?.second,t.light,...n?.maps.flatMap(V=>V.kind==="buffer"?[V.data.data]:[V.slot?.texture,V.slot?.sampler])??[]],me=Xe.get(he)??[],qe=me.find(({keys:V})=>V.every((ve,ge)=>ve===Te[ge]));if(qe)return qe.code;let Ae=H.resolve({names:"random",config:n?.config,externals:{...n?.externals,Surface:Ge,SurfaceInput:at,LightInput:jt,VertexInput:Xt,VertexOutput:Kt,...t.vertex&&{userVertex:t.vertex},...t.instances&&{instancePlacement:t.instances.place},volumeScatter:t.volume??Pe.volume,liquidSurface:t.liquid??Pe.liquid,oceanShoal:t.ocean??Pe.ocean,userSurface:M??ct,...b?.second&&{secondSurface:b.second},...t.light&&{userLight:t.light}},template:he});return me.push({keys:Te,code:Ae}),Xe.set(he,me),Ae}function Br(t){switch(t){case"opaque":case"mask":return;case"blend":return{color:{srcFactor:"src-alpha",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"premultiplied":return{color:{srcFactor:"one",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}};case"add":return{color:{srcFactor:"src-alpha",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}};case"multiply":return{color:{srcFactor:"dst",dstFactor:"one-minus-src-alpha"},alpha:{srcFactor:"one",dstFactor:"one-minus-src-alpha"}}}}var gt=[{arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"},{shaderLocation:1,offset:12,format:"float32x3"},{shaderLocation:2,offset:24,format:"float32x3"}]},{arrayStride:de,attributes:[{shaderLocation:3,offset:0,format:"float32x2"},{shaderLocation:4,offset:8,format:"float32x4"},{shaderLocation:5,offset:24,format:"float32x2"},{shaderLocation:6,offset:32,format:"float32"}]}],Ce={arrayStride:36,attributes:[{shaderLocation:0,offset:0,format:"float32x3"}]},Ur={arrayStride:de,attributes:[]},yt={arrayStride:4,stepMode:"instance",attributes:[{shaderLocation:9,offset:0,format:"uint32"}]};function tt(t){return t?[Ce,Ur,yt]:[Ce]}function xe(t,e,r,i=!1,s=i?gt:[Ce]){return{layout:e,vertex:{module:t,entryPoint:r===4?"atlasShadowMain":"shadowMain",buffers:s,constants:r===4?void 0:{shadowLayer:r}},fragment:i?{module:t,entryPoint:"shadowMask",targets:[]}:void 0,primitive:{topology:"triangle-list",cullMode:"none"},depthStencil:{format:r===4?"depth32float":"depth16unorm",depthWriteEnabled:!0,depthCompare:"less",depthBias:2,depthBiasSlopeScale:2}}}function Cr(t){for(let r=0;r<t.length;r++)if(t[r]>65535)return t;let e=new Uint16Array(t.length+t.length%2);return e.set(t),e}var $r=new Float32Array(28);function rt(t,e){if(t)for(let[r,i]of t)e?.has(i)||(t.delete(r),xt(i))}function le(t){return t.colorTexture||t.ormTexture||t.normalTexture||t.detailNormalTexture||t.emissiveTexture||t.gltf?.occlusion||t.textures?.length||t.buffers?.length||t.particles}var Rr=t=>t instanceof Error?t:new Error(String(t)),Se=()=>import("./sceneLights.js").then(({sceneLights:t})=>t(re)),it=class t{constructor(e,r,i,s,n){this.device=e;this.outputFormat=i;this.sceneFormat=s;this.world=n;this.quality=r,this.msaaCount=r.msaa,this.localShadows=this.hasLocalLightShadow(),this.multiProbeVolumes=n.count(ee)>1,this.syncDirectionalShadowFeatures();let a=be.findLastIndex(l=>n.count(l))+1;this.laterComponents=be.slice(0,a),this.unusedComponents=[...be.slice(a),...sr.filter(l=>!n.count(l))];let o=Mr(e);this.deviceCache=o,this.sharedLayout=o.sharedLayout,this.batchLayout=o.batchLayout,this.shadowLayout=o.shadowLayout,this.atlasTileReadLayout=o.atlasTileReadLayout,this.materialLayout=o.materialLayout,this.reflectionSampler=o.reflectionSampler,this.shadowSampler=o.shadowSampler,this.defaultAttrsBuffer=o.defaultAttrsBuffer,this.texturedLayouts=o.texturedLayouts,this.pipelines=o.pipelines,this.pendingPipelines=o.pendingPipelines,this.liquidBindings=this.createLiquidBindings(!1),this.frameBuffer=e.createBuffer({size:_e*tr,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.batchBuffer=e.createBuffer({size:this.maxBatches*je,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterParamsBuffer=e.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),this.clusterCountsBuffer=e.createBuffer({size:He*4,usage:GPUBufferUsage.STORAGE}),this.clusterIndicesBuffer=e.createBuffer({size:He*r.lightsPerCluster*4,usage:GPUBufferUsage.STORAGE}),this.unsubAsset=St(n,l=>{this.requestAsset(l)&&(this.assetsChanged=!0,n.requestRender())}),this.unsubEvict=Pt(l=>{if(this.nativeAssetIds.delete(l.id),l.kind==="texture")this.lutIds.delete(l.id),this.environment?.gpu.textureIds.delete(l.id);else if(l.kind==="renderTarget")this.outputs?.evict(l.id);else if(l.kind==="compute")this.computes?.evict(l.id),this.computeIds.delete(l.id);else if(l.kind==="buffer")this.countBufferIds.delete(l.id);else if(l.kind==="effect")this.effects?.evict(l.id),this.effectIds.delete(l.id);else if(l.kind==="mesh"){let f=this.meshBuffers.get(l.id);f&&(f.vertices.destroy(),f.attrs!==this.defaultAttrsBuffer&&f.attrs.destroy(),f.indices.destroy(),f.skin?.destroy(),this.meshBuffers.delete(l.id))}else if(l.kind==="material"){let f=this.materialGpus.get(l.id);f&&(f.uniform.destroy(),this.materialGpus.delete(l.id))}})}deviceCache;sharedLayout;batchLayout;shadowLayout;atlasTileReadLayout;materialLayout;liquidBindings;reflectionSampler;shadowSampler;frameBuffer;defaultAttrsBuffer;clusterPipeline;clusterParamsBuffer;clusterCountsBuffer;clusterIndicesBuffer;batchBuffer;maxBatches=256;texturedLayouts;pipelines;pendingPipelines;pendingMaterials=new Map;textures;loadingTextures;skinGpu;loadingSkinGpu;disposed=!1;displayLayer;loadingDisplayLayer;reflectionsEnabled=!1;loadingReflectionSky;loads=0;onError=e=>console.error("one/game renderer failed",e);get loading(){return this.loads>0}load(e,r){this.loads++,Promise.resolve(e).then(()=>{this.disposed||Ee(r)},i=>{this.disposed||this.onError(Rr(i))}).finally(()=>this.loads--)}shadowPipelines=[];atlasShadowPipeline;atlasClearPipeline;clearPipelines;skyPipeline;reflectionSky;post;loadingPost;ocean;loadingOcean;oceanSurface;backing;outputs;loadingOutputs;needsOutputs=!1;depthOverlays={};loadingDepthOverlays={};liquidShade;loadingLiquidShade;effects;computes;cameraMaterials;instanceLevels;loadingLevels;lightProbes;occlusion;loadingLightProbes;loadingCameraMaterials;loadingComputes;loadingEffects;loadingLens={};environment;loadingEnvironment;areaLight;loadingAreaLights;ssr;loadingSsr;ssrRoughnessCeiling=0;ssrCeilingRevision=0;localShadows=!1;multiProbeVolumes=!1;dirShadowMask=0;dirShadowCascades=0;effectIds=new Set;computeIds=new Set;countBufferIds=new Set;size=[0,0];msaaCount;nativeAssetIds=new Set([I]);assetsChanged=!1;lutIds=new Set;meshBuffers=new Map;materialGpus=new Map;unsubEvict;unsubAsset;quality;laterComponents;unusedComponents;static async requestDevice(){if(!navigator.gpu)throw new Error("WebGPU is not available in this browser");let e=await bt(navigator.gpu);if(!e)throw new Error("No WebGPU adapter is available");return e}static async create(e,r,i){let s=navigator.gpu.getPreferredCanvasFormat(),n=Ht(i),a=e.count(ye)>0||e.count(Ct)>0||e.count(Ut)>0;if(a)for(let f of e.query(ye)){let g=f.get(ye);if(g.clear==="color"&&g.clearColor.w<1){a=!1;break}}let o=Nt(r,a),l=new t(r,n,s,o,e);l.deviceCache.renderers.add(l);try{e.forEachReferencedAsset(p=>l.requestAsset(p)),l.reflectionsEnabled=e.count($t)>0;for(let p of e.query(De)){let{lut:d}=p.get(De);d&&l.lutIds.add(d)}let f=Array.from(l.nativeAssetIds).some(p=>W(p)?.kind==="material"&&st(p)?.value.tonemapped===!1),g=Promise.all([(e.count(Z)||e.count(Le)||e.count(ke))&&l.loadEnvironment(),e.count(ee)&&l.loadLightProbes(),e.count(kt)&&l.loadAreaLights(),e.count(J)&&l.loadSsr()]);l.loadingPost=Wt.create(r,s,o).then(p=>{if(l.disposed)return p.dispose();l.post=p});let c=n.antialias==="taa"?l.loadTemporal():e.count(Bt)&&l.loadLens("motionBlur");return await Promise.all([l.loadingPost,l.needsOutputs&&l.loadOutputs(),l.effectIds.size&&l.loadEffects(),(l.computeIds.size||l.countBufferIds.size)&&l.loadComputes(),e.count(Gt)&&l.loadLens("depthOfField"),g.then(()=>l.prepareCorePipelines()),Promise.all([g,c]).then(()=>l.prepareMaterials()),f&&l.loadDisplayLayer(),l.lutIds.size&&l.loadTextures(),e.count(Lt)&&l.loadDepthOverlay("ao"),e.count(It)&&l.loadDepthOverlay("volumetricFog")]),l}catch(f){throw l.dispose(),f}}shadowEntries(){return vt()}pipelineLayout(e){let r=e.map(A).join(":"),i=this.deviceCache.pipelineLayouts.get(r);return i||(i=this.device.createPipelineLayout({bindGroupLayouts:e}),this.deviceCache.pipelineLayouts.set(r,i)),i}createLiquidBindings(e){let r=e?"1":"0",i=this.deviceCache.liquidBindings.get(r);if(i)return i;let s=GPUShaderStage.FRAGMENT,n=GPUShaderStage.VERTEX|s,a=[{binding:0,visibility:s,texture:{sampleType:"float"}},{binding:1,visibility:s,sampler:{type:"filtering"}},{binding:2,visibility:s,texture:{sampleType:"float"}},{binding:3,visibility:s,texture:{sampleType:"depth",multisampled:!1}}];return e&&a.push({binding:4,visibility:n,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:5,visibility:s,texture:{sampleType:"float",viewDimension:"2d-array"}},{binding:6,visibility:n,sampler:{type:"filtering"}}),i=this.device.createBindGroupLayout({entries:a}),this.deviceCache.liquidBindings.set(r,i),i}createBatchLayout(e,r){let i=[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform",hasDynamicOffset:!0}},{binding:1,visibility:GPUShaderStage.VERTEX|GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}];return e.length&&i.push(...this.textures.materialLayoutEntries(e)),r&&i.push({binding:r.skinBinding,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}),this.device.createBindGroupLayout({entries:i})}loadTextures(){return this.loadingTextures??=Promise.all([import("./textureGpu.js"),import("./materialTextures.js")]).then(([{TextureUploads:e},{materialTextures:r,materialLayoutEntries:i}])=>{this.disposed||(this.textures={uploads:new e(this.device),materialTextures:r,materialLayoutEntries:i})})}loadLiquidShade(){return this.loadingLiquidShade??=import("./liquidShade.js").then(({liquidShadeWGSL:e})=>{this.liquidShade=e})}shaderSource(e){let r=this.deviceCache.shaderModules,i=r.get(e);return i||r.set(e,i={id:r.size}),i}shaderModule(e){let r=this.shaderSource(e),i=r.module?.deref();if(i)return i;let s=this.device.createShaderModule({code:globalThis.__peachStartWorldRenderer?e:Zt(e)});return r.module=new WeakRef(s),s}compilePipelineAsync(e,r){let i=this.pipelines.get(e);if(i)return Promise.resolve(i);let s=this.pendingPipelines.get(e);if(!s){let n=this.deviceCache.compiling,a=n.length>=8?n.shift():void 0,o=()=>this.device.createRenderPipelineAsync(r());s=(a?a.then(o,o):o()).then(l=>(this.pipelines.set(e,l),this.pendingPipelines.delete(e),l)).catch(l=>{throw this.pendingPipelines.delete(e),l}),n.push(s),this.pendingPipelines.set(e,s)}return s}createSkyPipeline(e,r){let i=this.shaderModule(ur(e,r?.shader));return this.device.createRenderPipelineAsync({layout:r?this.pipelineLayout([this.sharedLayout,r.emptyLayout,r.layout]):this.deviceCache.clearLayout,vertex:{module:i,entryPoint:"skyVertex"},fragment:{module:i,entryPoint:"skyFragment",targets:[{format:this.sceneFormat}]},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"always"},multisample:{count:e?1:this.msaaCount}})}loadReflectionSky(){let e=()=>{let i=this.deviceCache.reflectionSky.get(this.sceneFormat);return i||(i=this.createSkyPipeline(!0).catch(s=>{throw this.deviceCache.reflectionSky.delete(this.sceneFormat),s}),this.deviceCache.reflectionSky.set(this.sceneFormat,i)),i},{environment:r}=this;return this.loadingReflectionSky??=Promise.all([r?r.reflectionSky??this.createSkyPipeline(!0,r.gpu):e(),this.world.nativeWorld?.(6,4)]).then(([i])=>{this.disposed||(r?r.reflectionSky=i:this.reflectionSky=i)}).catch(i=>{throw this.loadingReflectionSky=void 0,i})}loadEnvironment(){return this.loadingEnvironment??=Promise.all([import("./environmentGpu.js"),this.world.nativeWorld?.(6,3)]).then(async([{EnvironmentGpu:e}])=>{if(this.disposed)return;let r=await e.create(this.device,this.shadowEntries(),this.laterComponents.includes(ee),!this.unusedComponents.includes(Le),!this.unusedComponents.includes(ke),this.sceneFormat);if(this.disposed){r.neutral.destroy();return}for(let n of this.world.query(Z))r.textureIds.add(n.get(Z).texture);let[i,s]=await Promise.all([this.createSkyPipeline(!1,r),this.reflectionsEnabled?this.createSkyPipeline(!0,r):void 0,r.textureIds.size&&this.loadTextures(),this.reflectionsEnabled&&this.world.nativeWorld?.(6,4)]);this.disposed?r.neutral.destroy():this.environment={gpu:r,sky:i,reflectionSky:s}})}loadLevels(){return this.loadingLevels??=Promise.all([import("./instanceLevels.js"),this.world.nativeWorld?.(6,2)]).then(([{InstanceLevels:e}])=>{this.instanceLevels=new e(this.device)})}loadLightProbes(){return this.loadingLightProbes??=Promise.all([import("./lightProbesGpu.js"),this.loadEnvironment(),this.world.nativeWorld?.(6,1),Se()]).then(async([{LightProbesGpu:e,materialProbesWGSL:r},,,i])=>{let s=this.deviceCache,n=await(s.lightProbes??=e.create(this.device,i).catch(a=>{throw s.lightProbes=void 0,a}));this.disposed||!this.environment||(this.environment.gpu.shader+=r,this.lightProbes=n)})}loadAreaLights(){return this.loadingAreaLights??=Promise.all([import("./areaLightGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{areaLightWGSL:e}])=>{this.areaLight=e})}currentSsrRoughnessCeiling(){let e=0;for(let r of this.world.query(J)){let i=r.get(J).maxRoughness;i>e&&(e=i)}return Math.min(1,Math.max(.05,e||.55))}usesSsr(e,r,i){if(!r||e.shading!=="lit"||e.cameraMaterial||!this.ssr)return!1;let s=this.ssrRoughnessCeiling;return pe(e,i)<s||e.clearcoat>0&&e.clearcoatRoughness<s}loadSsr(){return this.loadingSsr??=Promise.all([import("./ssrGpu.js"),this.world.nativeWorld?.(6,4)]).then(async([{ssrGpu:e,ssrWGSL:r}])=>{let i=await e(this.device,1,this.sceneFormat);this.disposed?i.dispose():(this.ssrRoughnessCeiling=Math.max(this.ssrRoughnessCeiling,this.currentSsrRoughnessCeiling()),this.ssr={gpu:i,wgsl:r})})}hasLocalLightShadow(){if(this.world.count(Y)===0||this.world.count(We)===0&&this.world.count(Ne)===0)return!1;for(let e of this.world.query(Y))if(this.world.has(e.id,We)||this.world.has(e.id,Ne))return!0;return!1}syncDirectionalShadowFeatures(){let e=Math.min(4,this.quality.maxCascades);if(this.dirShadowMask===7&&this.dirShadowCascades>=e||this.world.count(Y)===0||this.world.count(Ve)===0)return!1;let r=this.dirShadowMask,i=this.dirShadowCascades;for(let s of this.world.query(Y)){if(!this.world.has(s.id,Ve))continue;let n=s.get(Y).filter;r|=n==="pcss"?4:n==="pcf"?2:1;let a=3;this.world.has(s.id,Rt)?a=3:this.world.has(s.id,Oe)&&(a=Math.max(1,Math.min(4,s.get(Oe).count)));let o=Math.min(a,e);o>i&&(i=o)}return r===this.dirShadowMask&&i===this.dirShadowCascades?!1:(this.dirShadowMask=r,this.dirShadowCascades=i,!0)}get materialFeatures(){return+!!this.environment|+!!this.areaLight<<1|+!!this.effects?.postPipelines.motion<<2|Number(this.reflectionsEnabled)<<3|+!!this.lightProbes<<4|+!!this.ssr<<5|Number(this.localShadows)<<6|Number(this.multiProbeVolumes)<<7|this.dirShadowMask<<8|this.dirShadowCascades<<11|this.ssrCeilingRevision<<14}directionalShadows(e){let r=Array(4).fill(e(0));for(let i=1;i<Math.min(4,this.quality.maxCascades);i++)r[i]=e(i);return r}async prepareCorePipelines(){let e=this.deviceCache,r,i,s=()=>r??=this.shaderModule(Q({},{pass:"shadow"})),n=()=>i??=this.shaderModule(cr),a=this.directionalShadows(u=>this.compilePipelineAsync(`dir-shadow/${u}`,()=>xe(s(),e.dirShadowLayout,u)));e.coreBase||(e.coreBase=Promise.all([this.device.createRenderPipelineAsync(xe(s(),e.atlasShadowLayout,4)),this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:n(),entryPoint:"depthClearVertex"},primitive:{topology:"triangle-list"},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"}}),this.device.createComputePipelineAsync({label:"clustered forward light assignment",layout:"auto",compute:{module:this.shaderModule(Et),entryPoint:"assign"}})]).then(([u,h,y])=>({atlasShadow:u,atlasClear:h,cluster:y})).catch(u=>{throw e.coreBase=void 0,u}));let o=`${this.msaaCount}:${this.sceneFormat}`,l=e.coreMsaa.get(o);if(!l){let u=n(),h=y=>this.device.createRenderPipelineAsync({layout:e.clearLayout,vertex:{module:u,entryPoint:"depthClearVertex"},fragment:{module:u,entryPoint:"cameraClear",targets:[{format:this.sceneFormat,writeMask:y?GPUColorWrite.ALL:0}]},depthStencil:{format:"depth32float",depthWriteEnabled:!0,depthCompare:"always"},multisample:{count:this.msaaCount}});l=Promise.all([h(!1),h(!0)]).then(([y,v])=>({clear:[y,v]})).catch(y=>{throw e.coreMsaa.delete(o),y}),e.coreMsaa.set(o,l)}let f;this.environment||(f=e.coreSky.get(o),f||(f=this.createSkyPipeline(!1).catch(u=>{throw e.coreSky.delete(o),u}),e.coreSky.set(o,f)));let[g,c,p,d]=await Promise.all([e.coreBase,l,Promise.all(a),f,this.reflectionsEnabled&&this.loadReflectionSky()]);this.shadowPipelines=p,this.atlasShadowPipeline=g.atlasShadow,this.atlasClearPipeline=g.atlasClear,this.skyPipeline=this.environment?.sky??d,this.clearPipelines=c.clear,this.clusterPipeline=g.cluster}currentMaterial(e){return!this.disposed&&this.nativeAssetIds.has(e.id)&&W(e.sourceId)?.version===e.version}ensureMaterialGpu(e,r){let{id:i,value:s}=e,n=this.materialGpus.get(i),a=n?.features===this.materialFeatures?n:void 0;if(a?.version===e.version&&(!r||a.skin))return a;if(s.liquid&&!s.ocean&&!this.liquidShade)return this.load(this.loadLiquidShade(),i),r&&!a?.skin?void 0:a;if(le(s)&&!this.textures)return this.load(this.loadTextures(),i),r&&!a?.skin?void 0:a;let o=this.materialFeatures,l=`${i}:${e.version}:${o}:${!!r}`;if(this.pendingMaterials.has(l))return r&&!a?.skin?void 0:a;let f=this.textures?.materialTextures(s),g=this.materialBatchLayout(f?.maps),c=r?this.materialBatchLayout(f?.maps,r):void 0,p=!0,d=S=>{let b=this.pipelines.get(S);return b||(p=!1),b},u=this.materialPipelines(s,f,g,d),h=r?this.materialPipelines(s,f,c,d,r):void 0,y=S=>{let[b,B,G,w,L,...P]=S;if(!b)return;let M=[];for(let $ of P){if(!$)return;M.push($)}return[b,B,G,w,L,...M]},v=p?y(u):void 0,m=p&&h?y(h):void 0;if(p&&v&&(!r||m)){let S=this.installMaterialGpu(e,v,g,f,n?.uniform);if(r&&m&&c){let[b,B,G,w,L,...P]=m;S.skin={scene:b,reflection:B,motion:G,display:w,survey:L,shadows:P,layout:c}}return S}let x=(S,b)=>this.compilePipelineAsync(S,b),k=Promise.all([Promise.all(this.materialPipelines(s,f,g,x)),r&&c?Promise.all(this.materialPipelines(s,f,c,x,r)):void 0]).then(([S,b])=>{if(!this.currentMaterial(e)||this.materialFeatures!==o)return;let B=this.installMaterialGpu(e,S,g,f,this.materialGpus.get(i)?.uniform);if(b&&c){let[G,w,L,P,M,...$]=b;B.skin={scene:G,reflection:w,motion:L,display:P,survey:M,shadows:$,layout:c}}}).finally(()=>{this.pendingMaterials.delete(l)});return this.pendingMaterials.set(l,k),this.load(k,i),r&&!a?.skin?void 0:a}oceanBindings(){return this.oceanSurface??=Ot(this.device,this.createLiquidBindings(!0)),this.oceanSurface.gpu}loadOcean(){return this.loadingOcean??=Promise.resolve().then(async()=>{if(this.disposed)return;let e=this.oceanBindings(),[{OceanWaves:r}]=await Promise.all([import("./ocean.js"),this.world.nativeWorld?.(6,1)]);if(this.disposed)return;let i=await r.create(this.device,e);this.disposed?i.dispose():this.ocean=i}).catch(e=>{throw this.loadingOcean=void 0,e})}async prepareMaterials(){let e=this.deviceCache.surfaces.collect(this.nativeAssetIds);await Promise.all([e.some(({asset:r})=>r.value.ocean)&&this.loadOcean(),...e.map(async({id:r,asset:i})=>{if(r!==i.id)return;le(i.value)&&await this.loadTextures(),i.value.liquid&&!i.value.ocean&&await this.loadLiquidShade();let s=this.textures?.materialTextures(i.value),n=this.materialBatchLayout(s?.maps),a=await Promise.all(this.materialPipelines(i.value,s,n,(o,l)=>this.compilePipelineAsync(o,l)));this.currentMaterial(i)&&this.installMaterialGpu(i,a,n,s)})])}materialBatchLayout(e=[],r){if(!e.length&&!r)return;let i=[r?"skin":"",...e.map(n=>n.kind!=="buffer"&&n.slot?`${n.kind}+`:n.kind)].join("/"),s=this.texturedLayouts.get(i);return s||this.texturedLayouts.set(i,s=this.createBatchLayout(e,r)),s}materialPipelines(e,r,i,s,n){let a=[...gt,...n?[n.skinVertexLayout]:[],...e.instances?.levels?[yt]:[]],o=this.environment?.gpu,l=e.cameraMaterial,f=!!(e.liquid||e.decal)||e.transmission>0,g=(e.alpha==="opaque"||e.alpha==="mask")&&!f,c=g&&!l&&!e.volume?this.lightProbes:void 0,p=this.usesSsr(e,g,r)?this.ssr:void 0,d=ft(e,r),u=r?void 0:this.deviceCache.surfaces.get(e)?.pair,h=pt(e,r),y=Gr(e,r,u),v=ht(e,r),m=mt(e,r),x=!r&&!le(e)&&!Me(u?.first??e.surface)&&!Me(u?.second),k=(w,L=!1)=>Q(e,{reflectionBound:!w&&f,reflect:w,multisampled:!1,maps:r,skin:n,liquidShade:this.liquidShade,environment:o?.shader,areaLight:this.areaLight,survey:!w&&!L?c?.survey(x):void 0,ssr:!w&&!L?p?.wgsl:void 0,probeMirror:d,dielectric:h,unitOcclusion:y,matteSpread:v,fullRough:m,localShadows:this.localShadows,multiProbeVolumes:this.multiProbeVolumes,dirShadowMask:this.dirShadowMask,dirShadowCascades:this.dirShadowCascades,display:L,pair:u}),S=k(!1),b=(w,L=!1,P=!1)=>{let M=w||L?k(w,L):S,$=!w&&!!e.decal,F=!w&&!L&&!P?p:void 0,z=P?c.pipelines.capture:!w&&f?e.ocean?this.oceanBindings().layout:this.liquidBindings:F?.gpu.layout,q=P?"r8uint":l?.format??(L?er:this.sceneFormat),E=w||l?.format||P?1:this.msaaCount,j=P?["survey",e.shading,A(i??this.batchLayout),A(o?.layout??this.shadowLayout),A(z),this.shaderSource(M).id].join("/"):[e.alpha,e.shading,w,L,q,e.liquid,$,!!F,e.depthWrite,e.doubleSided,E,A(i??this.batchLayout),A(o?.layout??this.shadowLayout),z?A(z):0,this.shaderSource(M).id].join("/");return s(j,()=>{let O=i||z||o?this.pipelineLayout([this.sharedLayout,i??this.batchLayout,o?.layout??this.shadowLayout,...z?[z]:[]]):this.materialLayout,D=this.shaderModule(l?.code?.(M)??M);return{layout:O,vertex:{module:D,entryPoint:"vertexMain",buffers:a},fragment:{module:D,entryPoint:P?e.shading==="lit"?"captureLit":"captureUnlit":e.shading==="lit"?"litMain":"unlitMain",targets:[{format:q,blend:l?.format||P?void 0:Br(e.alpha),...P?{writeMask:0}:void 0}]},primitive:{topology:"triangle-list",cullMode:P?"none":$?"front":e.doubleSided?"none":"back",frontFace:w?"cw":"ccw"},depthStencil:P?void 0:{format:"depth32float",depthWriteEnabled:$?!1:e.depthWrite,depthCompare:$?"greater-equal":"less"},multisample:{count:E}}})},B=this.effects?.postPipelines.motion,G;if(B&&g&&e.depthWrite&&!l){let w=Q(e,{pass:"motion",maps:e.vertex||e.particles?r:void 0,skin:n})+B.vertexWGSL,L=i??this.batchLayout,P=!e.vertex&&!e.particles&&!n?tt(!!e.instances?.levels):a;G=s(`motion/${e.doubleSided}/${this.msaaCount}/${A(L)}/${this.shaderSource(w).id}`,()=>B.material(this.shaderModule(w),this.pipelineLayout([this.sharedLayout,L,B.empty,B.vertices]),P,e.doubleSided,this.msaaCount))}return[b(!1),this.reflectionsEnabled&&g&&!l?b(!0):void 0,G,e.tonemapped||l?void 0:b(!1,!0),c?b(!1,!1,!0):void 0,...!l&&(e.alpha==="mask"||e.alpha==="opaque"&&(e.vertex||e.instances||e.particles||n))?this.materialShadows(e,r,i,s,a,n):[]]}materialShadows(e,r,i,s,n,a){let o=Q(e,{pass:"shadow",maps:e.alpha==="mask"||e.vertex||e.particles?r:void 0,skin:a}),l,f=i??this.batchLayout,g=i?this.pipelineLayout([this.sharedLayout,f]):this.deviceCache.dirShadowLayout,c=i?this.pipelineLayout([this.sharedLayout,f,this.atlasTileReadLayout]):this.deviceCache.atlasShadowLayout,p=A(f),d=e.alpha!=="mask"&&!e.vertex&&!e.particles&&!a?tt(!!e.instances?.levels):n,u=h=>s(`shadow/${e.alpha}/${h}/${p}/${this.shaderSource(o).id}`,()=>xe(l??=this.shaderModule(o),h===4?c:g,h,e.alpha==="mask",d));return[...this.directionalShadows(u),u(4)]}installMaterialGpu(e,[r,i,s,n,a,...o],l,f,g=this.device.createBuffer({size:112,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})){let c=e.value,p=!!c.liquid||c.transmission>0||!!c.decal,d=(c.alpha==="opaque"||c.alpha==="mask")&&!p;this.writeMaterialUniform(g,c);let u={version:e.version,features:this.materialFeatures,uniform:g,scenePipeline:r,reflectionPipeline:i,motion:s,displayPipeline:n,survey:a,shadowVariants:o,layout:l,maps:f?.maps,alpha:c.alpha,liquid:p,ocean:!!c.ocean,ssr:this.usesSsr(c,d,f),sort:c.sort};return this.materialGpus.set(e.id,u),u}writeMaterialUniform(e,r){let i=$r;i[0]=r.color[0],i[1]=r.color[1],i[2]=r.color[2],i[3]=r.color[3],i[4]=r.emissive[0],i[5]=r.emissive[1],i[6]=r.emissive[2],i[7]=r.alphaCutoff,i[8]=r.roughness,i[9]=r.metalness,i[10]=this.deviceCache.surfaces.get(r)?.index??0,i[11]=r.alpha==="multiply"?1:0,i[12]=r.normalScale??1,i[13]=r.gltf?.strength??1,i[14]=r.clearcoatRoughness,i[15]=r.detailScale??8,i[16]=r.transmission,i[17]=r.ior,i[18]=r.thickness,i[19]=r.clearcoat,i[20]=r.attenuationColor[0],i[21]=r.attenuationColor[1],i[22]=r.attenuationColor[2],i[23]=Number.isFinite(r.attenuationDistance)?r.attenuationDistance:0,i[24]=((r.ior-1)/(r.ior+1))**2*r.specular,i[25]=r.environmentIntensity,i[26]=r.specular,i[27]=r.detailStrength??.35,this.device.queue.writeBuffer(e,0,i)}ensureMeshGpu(e){if(!W(e))return;let i=Mt.resolve(e);if(!i)return;let s=i.value,n=this.meshBuffers.get(i.id),a=n?.version===i.record.version?n:void 0,o=s.skin&&At.animated?.has(this.world);if(a&&(!o||a.skin))return a;o&&!this.skinGpu&&(this.loadingSkinGpu??=import("./skinGpu.js").then(v=>{this.disposed||(this.skinGpu=v)}),this.load(this.loadingSkinGpu,I));let l=o&&s.skin?this.skinGpu?.skinBuffer(this.device,s.skin,s.vertices.length/9):void 0;if(a)return a.skin=l,Fe(i.id,i.record.gpu+(l?.size??0)),a;let f=this.device.createBuffer({size:Math.max(36,s.vertices.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(f,0,s.vertices);let g=this.world.nativeWorld?.index16?Cr(s.indices):s.indices,c=this.device.createBuffer({size:Math.max(4,g.byteLength),usage:GPUBufferUsage.INDEX|GPUBufferUsage.COPY_DST});this.device.queue.writeBuffer(c,0,g);let p=_t(s),d=this.defaultAttrsBuffer,u=0;p&&(d=this.device.createBuffer({size:Math.max(de,p.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST}),this.device.queue.writeBuffer(d,0,p),u=p.byteLength);let h=s.vertices.byteLength+c.size+u+(l?.size??0),y={vertices:f,attrs:d,indices:c,index16:g.BYTES_PER_ELEMENT===2,count:s.indices.length,radius:s.radius,skin:l,version:i.record.version};return n&&(n.vertices.destroy(),n.attrs!==this.defaultAttrsBuffer&&n.attrs.destroy(),n.indices.destroy(),n.skin?.destroy()),this.meshBuffers.set(i.id,y),Fe(i.id,h),y}requestAsset(e){if(this.nativeAssetIds.has(e))return!1;let r=W(e)?.kind;return r==="effect"?this.effectIds.has(e)?!1:(this.effectIds.add(e),this.loadingPost&&!this.loadingEffects?this.load(this.loadEffects(),e):!this.textures&&this.effects?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):r==="compute"?this.computeIds.has(e)?!1:(this.computeIds.add(e),this.loadingPost&&!this.loadingComputes?this.load(this.loadComputes(),e):this.loadingPost&&!this.textures&&this.computes?.needsTextures([e])&&this.load(this.loadTextures(),e),!0):r==="buffer"?this.countBufferIds.has(e)?!1:(this.countBufferIds.add(e),this.loadingPost&&!this.loadingComputes&&this.load(this.loadComputes(),e),!0):r!=="mesh"&&r!=="material"&&r!=="renderTarget"?!1:(this.nativeAssetIds.add(e),r==="renderTarget"&&(this.needsOutputs=!0,this.loadingPost&&!this.loadingOutputs&&this.load(this.loadOutputs(),e)),!0)}loadComputes(){return this.loadingComputes??=Promise.all([import("./computeGpu.js"),Se(),this.world.nativeWorld?.(6,2)]).then(async([{ComputeGpu:e},r])=>{if(this.disposed)return;let i=new e(this.device,!1,this.world,r);this.computes=i,!this.textures&&i.needsTextures(this.computeIds)&&await this.loadTextures()})}loadOutputs(){return this.loadingOutputs??=Promise.all([import("./renderTargetGpu.js"),this.world.nativeWorld?.(6,1),this.loadingPost]).then(([{RenderTargetGpu:e}])=>{this.disposed||(this.outputs=new e(this.device,this.post,this.msaaCount,this.world))})}loadCameraMaterials(){return this.loadingCameraMaterials??=Promise.all([import("./cameraMaterial.js"),this.world.nativeWorld?.(6,1)]).then(([{CameraMaterials:e}])=>{this.cameraMaterials=new e})}loadDepthOverlay(e){return this.loadingDepthOverlays[e]??=Promise.all([this.world.nativeWorld?.(6,4),e==="ao"?import("./ambientOcclusionGpu.js").then(({ambientOcclusionGpu:r})=>r(this.device,1,this.sceneFormat)):import("./volumetricFogGpu.js").then(({volumetricFogGpu:r})=>r(this.device,1,Q({}),this.sharedLayout,this.shadowLayout,this.sceneFormat))]).then(([,r])=>{this.disposed?r.uniform.destroy():this.depthOverlays[e]=r})}loadEffects(){return this.loadingEffects??=Promise.all([import("./effectGpu.js"),Se(),this.world.nativeWorld?.(6,1),this.loadingPost]).then(async([{EffectGpu:e},r])=>{if(this.disposed)return;let i=await e.create(this.device,this.post,this.outputFormat,!1,r);this.disposed||(this.effects=i,await Promise.all([i.prepare(this.effectIds),i.needsTextures(this.effectIds)&&this.loadTextures()]))})}loadLens(e){return this.loadingLens[e]??=this.loadEffects().then(async()=>{let r=this.effects;!r||this.disposed||(e==="depthOfField"?await r.loadDepthOfField():r.postPipelines.motion=await import("./motionGpu.js").then(({motionGpu:i})=>i(this.device,r,this.quality)))})}async loadTemporal(){let[{temporalGpu:e}]=await Promise.all([import("./temporalGpu.js"),this.loadLens("motionBlur")]),r=this.effects,i=r?.postPipelines.motion;i&&(r.postPipelines.temporal=await e(this.device,r,i.input,this.outputFormat))}requestNativeAssets(e){if(!this.localShadows&&this.hasLocalLightShadow()&&(this.localShadows=!0,this.assetsChanged=!0),!this.multiProbeVolumes&&this.world.count(ee)>1&&(this.multiProbeVolumes=!0,this.assetsChanged=!0),this.syncDirectionalShadowFeatures()&&(this.assetsChanged=!0),this.ssr&&this.world.count(J)>0){let i=this.currentSsrRoughnessCeiling();i>this.ssrRoughnessCeiling&&(this.ssrRoughnessCeiling=i,this.ssrCeilingRevision++,this.assetsChanged=!0)}if(!e?.length)return this.assetsChanged;let r=this.assetsChanged;for(let i of e)if(i===0&&this.oceanSurface)this.loadingOcean||this.load(this.loadOcean(),I);else if(i===1||i===4){let s=i===1?"ao":"volumetricFog";this.load(this.loadDepthOverlay(s),I)}else if(i===2)this.load(this.loadEnvironment(),I);else if(i===3)this.load(this.loadAreaLights(),I);else if(i===5||i===6){let s=i===5?"depthOfField":"motionBlur";this.load(this.loadLens(s),I)}else if(i===7)this.reflectionsEnabled=!0,this.load(this.loadReflectionSky(),I);else if(i===8)this.load(this.loadCameraMaterials(),I);else if(i===9)this.lightProbes||this.load(this.loadLightProbes(),I);else if(i===10&&!this.occlusion)this.load(Promise.all([import("./occlusionGpu.js"),this.world.nativeWorld?.(6,4)]).then(([{occlusionGpu:s}])=>s(this.device,!1)).then(s=>{this.occlusion=s}),I);else if(i===11&&!this.ssr)this.load(this.loadSsr(),I);else if(W(i)?.kind==="texture"){let s=this.environment?.gpu;if(s){for(let n of this.world.query(Z))if(n.get(Z).texture===i){s.textureIds.has(i)||(s.textureIds.add(i),this.textures||this.load(this.loadTextures(),i),r=!0);break}if(s.textureIds.has(i))continue}if(this.lutIds.has(i))continue;this.lutIds.add(i),this.textures||this.load(this.loadTextures(),i),r=!0}else this.requestAsset(i)&&(r=!0);return r}nativeAssets(){this.assetsChanged=!1;let e=[];for(let c of this.nativeAssetIds){if(W(c)?.kind!=="mesh")continue;let p=this.ensureMeshGpu(c);p&&e.push({id:c,vertices:p.vertices,attrs:p.attrs,indices:p.indices,index16:p.index16,count:p.count,radius:p.radius,lods:zt(c),skin:p.skin})}let r=[],i=this.cameraMaterials?.variants;if(i)for(let c of i.values())this.nativeAssetIds.delete(c);let s=this.cameraMaterials?.assets(this.world,this.nativeAssetIds);rt(i,this.nativeAssetIds);let n=this.textures?.uploads,a=e.some(c=>c.skin)?this.skinGpu:void 0;for(let{id:c,asset:p}of this.deviceCache.surfaces.collect(this.nativeAssetIds)){let d=this.ensureMaterialGpu(p,a);if(!d)continue;let u=p.value,h=(d.alpha==="opaque"||d.alpha==="mask")&&!d.liquid,y=n&&d.maps?.map(x=>n.bind(x,k=>this.requestAsset(k)));if(y?.includes(void 0))continue;let v;if(u.instances?.levels&&!u.cameraMaterial&&(v=this.instanceLevels?.get(u.instances.place,this.textures?.materialTextures(u),x=>this.load(x,c)),!v)){!this.instanceLevels&&!this.loadingLevels&&this.load(this.loadLevels(),c);continue}let m={id:c,opaque:h,liquid:d.liquid,ocean:d.ocean,ssr:d.ssr,depthWrite:u.depthWrite,shadows:h&&!u.cameraMaterial,displaced:!!u.vertex,defaultMaterial:c===I,sort:d.sort,scene:d.scenePipeline,reflection:d.reflectionPipeline,motion:d.motion,display:d.displayPipeline,survey:d.survey,shadowVariants:d.shadowVariants,skin:a&&d.skin,uniform:d.uniform,layout:d.layout,maps:y,levels:v};r.push(m)}e.sort((c,p)=>c.id-p.id);let o=c=>c.opaque?0:c.liquid?1:2;r.sort((c,p)=>o(c)-o(p)||c.sort-p.sort||c.id-p.id);let l=this.oceanSurface&&{...this.oceanSurface.gpu,...this.ocean?.nativeResources()},f=[];if(n)for(let c of this.lutIds){let{view:p,sampler:d}=n.get({id:c,kind:"3d",srgb:!1});W(c)?.state==="ready"&&f.push({id:c,group:this.post.lutGroup(p,d)})}let g=this.effects?.assets(this.effectIds,n,c=>this.requestAsset(c),(c,p)=>this.load(c,p));return r.some(c=>c.display)&&!this.displayLayer&&!this.loadingDisplayLayer&&this.load(this.loadDisplayLayer(),I),{meshes:e,materials:r,skinned:!!a,outputs:this.backing&&this.outputs?.assets(this.nativeAssetIds,this.size),ocean:l,luts:f,...this.depthOverlays,effects:g,computes:this.computes?.assets(this.computeIds,this.countBufferIds,n,c=>this.outputs?.view(c),(c,p)=>this.load(c,p)),cameraMaterials:s?.length?s:void 0,effectPost:this.effects?.postPipelines,displayLayer:this.displayLayer,occlusion:this.occlusion,ssr:this.ssr?.gpu,reflectionSky:this.reflectionSky,areaLights:!!this.areaLight,environment:this.environment&&{...this.environment.gpu.assets(n),rayLighting:this.lightProbes?.pipelines,sky:this.environment.sky,reflectionSky:this.environment.reflectionSky,samples:this.msaaCount}}}loadDisplayLayer(){return this.loadingDisplayLayer??=(()=>{let e=this.deviceCache,r=this.quality.antialias==="taa"?this.sceneFormat:this.outputFormat,i=e.displayLayers.get(r);if(!i){let s=this.shaderModule(`
@group(0) @binding(0) var layer: texture_2d<f32>;
@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn over(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return textureLoad(layer, vec2i(at.xy), 0);
}`),n={srcFactor:"one",dstFactor:"one-minus-src-alpha"};i=this.device.createRenderPipelineAsync({layout:"auto",vertex:{module:s,entryPoint:"cover"},fragment:{module:s,entryPoint:"over",targets:[{format:r,blend:{color:n,alpha:n}}]}}).catch(a=>{throw e.displayLayers.delete(r),a}),e.displayLayers.set(r,i)}return Promise.all([i,this.world.nativeWorld?.(6,4)]).then(([s])=>{this.disposed||(this.displayLayer=s)}).catch(s=>{throw this.loadingDisplayLayer=void 0,s})})()}nativeResources(){return{device:this.device,frame:this.frameBuffer,batch:this.batchBuffer,sceneLayout:this.sharedLayout,batchLayout:this.batchLayout,shadowLayout:this.shadowLayout,atlasReadLayout:this.atlasTileReadLayout,shadowSampler:this.shadowSampler,liquidLayout:this.liquidBindings,reflectionSampler:this.reflectionSampler,atlasShadow:this.atlasShadowPipeline,atlasClear:this.atlasClearPipeline,sky:this.skyPipeline,clear:this.clearPipelines,shadows:this.shadowPipelines,clusterPipeline:this.clusterPipeline,clusterParams:this.clusterParamsBuffer,clusterCounts:this.clusterCountsBuffer,clusterIndices:this.clusterIndicesBuffer,postUniform:this.post.uniform,neutralLut:this.post.neutralLut,batchStride:je,maxBatches:this.maxBatches,frameStride:_e,lightsPerCluster:this.quality.lightsPerCluster,maxCascades:this.quality.maxCascades,atlasSize:this.quality.shadowAtlas,sunShadow16:!0,resolvedDepth:!0,hdr11:this.sceneFormat==="rg11b10ufloat",...this.nativeAssets()}}nativeTargets(e,r){return(!this.backing||this.size[0]!==e||this.size[1]!==r)&&(this.backing=this.post.createTargets(e,r,this.msaaCount),this.size=[e,r],this.computes&&this.outputs&&Ee(I)),{...this.backing.native,outputs:this.outputs?.assets(this.nativeAssetIds,this.size)}}publishTargets(e,r,i,s){let n=this.backing;e(0,r,i,this.nativeTargets(...s)),n!==this.backing&&n?.dispose(),this.computes||this.outputs?.releaseRetired()}publishAssets(e){e(6,this.nativeAssets()),this.outputs?.releaseRetired()}dispose(){this.disposed=!0,this.deviceCache.renderers.delete(this),this.unsubEvict(),this.unsubAsset(),rt(this.cameraMaterials?.variants),this.textures?.uploads.dispose();for(let e of[this.frameBuffer,this.batchBuffer,this.clusterParamsBuffer,this.clusterCountsBuffer,this.clusterIndicesBuffer])e?.destroy();for(let e of this.meshBuffers.values())e.vertices.destroy(),e.attrs!==this.defaultAttrsBuffer&&e.attrs.destroy(),e.indices.destroy(),e.skin?.destroy();for(let e of this.materialGpus.values())e.uniform.destroy();this.post?.dispose();for(let e of Object.values(this.depthOverlays))e.uniform.destroy();this.ocean?.dispose(),this.oceanSurface?.dispose(),this.ssr?.gpu.dispose(),this.environment?.gpu.neutral.destroy(),this.backing?.dispose(),this.outputs?.dispose()}};export{it as Renderer,Ue as SurfaceSlots,Rr as asError,Sr as surfaceMinRoughness,Zr as surfacePreservesRoughness};
