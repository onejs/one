const maxDirectionals = 4

/** Frame Core writes these: the camera's frame, its lights and the shadow atlas */
const structs = /* wgsl */ `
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
  filterParams: vec4f, // normalBias, softness, filterKind, cube face border (0 for a spot)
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
  dirLights: array<DirLight, ${maxDirectionals}>,
  atlasParams: vec4f,
  displayParams: vec4f,
  clearColor: vec4f,
  viewportOrigin: vec2f,
  casterMask: u32,
  reflectionEnabled: f32,
}
`

const pcssBody = /* wgsl */ `
    var radius = softness;
    // at one texel or less a blocker search cannot change the filter radius.
    if (softness > texel) {
      let center = uv * shadowSize;
      let maxIdx = vec2i(i32(shadowSize) - 1);
      let span = softness * shadowSize;
      let o1 = vec2f(0.92, 0.38) * span;
      let o2 = vec2f(-0.38, 0.92) * span;
      let d0 = textureLoad(shadowMap, clamp(vec2i(center), vec2i(0), maxIdx), layerI, 0);
      let d1 = textureLoad(shadowMap, clamp(vec2i(center + o1), vec2i(0), maxIdx), layerI, 0);
      let d2 = textureLoad(shadowMap, clamp(vec2i(center - o1), vec2i(0), maxIdx), layerI, 0);
      let d3 = textureLoad(shadowMap, clamp(vec2i(center + o2), vec2i(0), maxIdx), layerI, 0);
      let d4 = textureLoad(shadowMap, clamp(vec2i(center - o2), vec2i(0), maxIdx), layerI, 0);
      if (min(d0, min(min(d1, d2), min(d3, d4))) >= z) {
        if (span >= 2.0) { return 1.0; }
        return textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z);
      }
      if (max(d0, max(max(d1, d2), max(d3, d4))) < z) {
        if (span >= 2.0) { return 0.0; }
        return textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z);
      }
      let gaps = max(0.0, z - d0) + max(0.0, z - d1) + max(0.0, z - d2) + max(0.0, z - d3) + max(0.0, z - d4);
      let hits = select(0.0, 1.0, d0 < z) + select(0.0, 1.0, d1 < z) + select(0.0, 1.0, d2 < z)
        + select(0.0, 1.0, d3 < z) + select(0.0, 1.0, d4 < z);
      // angular diameter times mean blocker distance gives the penumbra width.
      let cone = gaps / hits * angle * 0.5 / depthTexel;
      radius = min(softness, texel * sqrt(1.0 + cone * cone));
    }
    // these three pairs and the centre project to seven even steps on both texel axes.
    let u = vec2f(0.6, 0.2) * radius;
    let v = u.yx;
    let w = v - u;
    let sum = textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z)
      + textureSampleCompareLevel(shadowMap, shadowSampler, uv + u, layerI, z)
      + textureSampleCompareLevel(shadowMap, shadowSampler, uv - u, layerI, z)
      + textureSampleCompareLevel(shadowMap, shadowSampler, uv + v, layerI, z)
      + textureSampleCompareLevel(shadowMap, shadowSampler, uv - v, layerI, z)
      + textureSampleCompareLevel(shadowMap, shadowSampler, uv + w, layerI, z)
      + textureSampleCompareLevel(shadowMap, shadowSampler, uv - w, layerI, z);
    return sum * (1.0 / 7.0);`

const pcfBody = /* wgsl */ `
  let s = softness;
  let sum = textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(-s, -s), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(0.0, -s), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(s, -s), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(-s, 0.0), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(s, 0.0), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(-s, s), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(0.0, s), layerI, z)
    + textureSampleCompareLevel(shadowMap, shadowSampler, uv + vec2f(s, s), layerI, z);
  return sum * (1.0 / 9.0);`

const atlasShadows = /* wgsl */ `
fn sampleAtlasShadow(tileIdx: u32, world: vec3f, normal: vec3f) -> f32 {
  let tile = atlasTiles[tileIdx];
  let p = tile.viewProj * vec4f(world + normal * tile.filterParams.x * 16.0, 1.0);
  if (p.w <= 0.0) { return 1.0; }
  let ndc = p.xyz / p.w;
  var localUv = vec2f(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
  let border = tile.filterParams.w;
  if (ndc.z < 0.0 || ndc.z > 1.0) { return 1.0; }
  if (border > 0.0) {
    localUv = clamp(localUv, vec2f(border), vec2f(1.0 - border));
  } else if (any(localUv < vec2f(0.002)) || any(localUv > vec2f(0.998))) {
    return 1.0;
  }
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
`

function directionalShadowsWGSL(filterMask = 7, maxCascades = 4) {
  if (filterMask === 0 || maxCascades === 0) {
    return /* wgsl */ `
fn sampleDirectionalShadow(world: vec3f, normal: vec3f) -> f32 { return 1.0; }
${atlasShadows}
`
  }
  const hardOnly = filterMask === 1
  const pcfOnly = filterMask === 2
  const pcssOnly = filterMask === 4
  const filterExpr = hardOnly
    ? '0u'
    : pcfOnly
      ? '1u'
      : pcssOnly
        ? '2u'
        : 'u32(frame.sunShadowMeta.y)'
  const filterFn = hardOnly
    ? /* wgsl */ `
fn filterDirectionalShadow(layer: u32, coord: vec4f, filterKind: u32, softness: f32, shadowSize: f32) -> f32 {
  return textureSampleCompareLevel(shadowMap, shadowSampler, coord.xy, i32(layer), coord.z);
}`
    : pcfOnly
      ? /* wgsl */ `
fn filterDirectionalShadow(layer: u32, coord: vec4f, filterKind: u32, softness: f32, shadowSize: f32) -> f32 {
  let uv = coord.xy;
  let z = coord.z;
  let layerI = i32(layer);
  if (softness <= 0.0) {
    return textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z);
  }
${pcfBody}
}`
      : pcssOnly
        ? /* wgsl */ `
fn filterDirectionalShadow(layer: u32, coord: vec4f, filterKind: u32, softness: f32, shadowSize: f32) -> f32 {
  let uv = coord.xy;
  let z = coord.z;
  let depthTexel = coord.w;
  let texel = 1.0 / shadowSize;
  let angle = frame.dirLights[0].colorAngular.w;
  let layerI = i32(layer);
  if (softness <= 0.0 || angle <= 0.0) {
    return textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z);
  }
${pcssBody}
}`
        : /* wgsl */ `
fn filterDirectionalShadow(layer: u32, coord: vec4f, filterKind: u32, softness: f32, shadowSize: f32) -> f32 {
  let uv = coord.xy;
  let z = coord.z;
  let depthTexel = coord.w;
  let texel = 1.0 / shadowSize;
  let angle = frame.dirLights[0].colorAngular.w;
  let layerI = i32(layer);
  if (filterKind == 0u || softness <= 0.0 || (filterKind == 2u && angle <= 0.0)) {
    return textureSampleCompareLevel(shadowMap, shadowSampler, uv, layerI, z);
  }
  if (filterKind == 2u) {
${pcssBody}
  }
${pcfBody}
}`

  const c1 = maxCascades >= 2
  const c2 = maxCascades >= 3
  const c3 = maxCascades >= 4
  return /* wgsl */ `
struct ShadowCascadeHit {
  coord: vec4f,
  margin: f32,
  ok: bool,
}

fn tryDirectionalCascade(
  ortho: mat4x4f, world: vec3f, normal: vec3f, texel: f32, inset: f32, last: bool,
) -> ShadowCascadeHit {
  // one texel in world units, then in the depth range of this orthographic projection.
  let x = vec3f(ortho[0].x, ortho[1].x, ortho[2].x);
  let worldTexel = 2.0 * texel * inverseSqrt(dot(x, x));
  let p = world + normal * (frame.sunShadowParams.z * worldTexel);
  let ndc = ortho[0].xyz * p.x + ortho[1].xyz * p.y + ortho[2].xyz * p.z + ortho[3].xyz;
  let margin = 0.5 - 0.5 * max(abs(ndc.x), abs(ndc.y)) - select(inset, 0.0, last);
  if (margin < 0.0 || ndc.z < 0.0 || ndc.z > 1.0) {
    return ShadowCascadeHit(vec4f(0.0), 0.0, false);
  }
  let uv = ndc.xy * vec2f(0.5, -0.5) + 0.5;
  let d = vec3f(ortho[0].z, ortho[1].z, ortho[2].z);
  let depthTexel = worldTexel * length(d);
  return ShadowCascadeHit(vec4f(uv, ndc.z - frame.sunShadowParams.y * depthTexel, depthTexel), margin, true);
}

fn sampleDirectionalShadow(world: vec3f, normal: vec3f) -> f32 {
  let count = u32(frame.sunShadowParams.x);
  if (count == 0u) { return 1.0; }
  let shadowSize = max(frame.sunShadowMeta.x, 256.0);
  let texel = 1.0 / shadowSize;
  let filterKind = ${filterExpr};
  let softness = frame.sunShadowParams.w * texel * select(1.5, 1.0, filterKind == 2u);
  let blend = clamp(frame.sunShadowMeta.z, 0.0, 1.0) * 0.5;
  let inset = texel + select(0.0, softness, filterKind != 0u);
  // constant cascade indices keep ortho matrices in uniform registers on Metal.
  var layer = count;
  var next = count;
  var inner = vec4f(0.0);
  var outer = vec4f(0.0);
  var fade = 0.0;
  let h0 = tryDirectionalCascade(frame.cascadeMats[0], world, normal, texel, inset, ${c1 ? 'count == 1u' : 'true'});
  if (h0.ok) {
    layer = 0u;
    inner = h0.coord;${
      c1
        ? `
    if (count > 1u && h0.margin < blend) {
      fade = 1.0 - smoothstep(0.0, blend, h0.margin);
      let h1 = tryDirectionalCascade(frame.cascadeMats[1], world, normal, texel, inset, ${c2 ? 'count == 2u' : 'true'});
      if (h1.ok) { next = 1u; outer = h1.coord; }
    }`
        : ''
    }
  }${
    c1
      ? ` else if (count > 1u) {
    let h1 = tryDirectionalCascade(frame.cascadeMats[1], world, normal, texel, inset, ${c2 ? 'count == 2u' : 'true'});
    if (h1.ok) {
      layer = 1u;
      inner = h1.coord;${
        c2
          ? `
      if (count > 2u && h1.margin < blend) {
        fade = 1.0 - smoothstep(0.0, blend, h1.margin);
        let h2 = tryDirectionalCascade(frame.cascadeMats[2], world, normal, texel, inset, ${c3 ? 'count == 3u' : 'true'});
        if (h2.ok) { next = 2u; outer = h2.coord; }
      }`
          : ''
      }
    }${
      c2
        ? ` else if (count > 2u) {
      let h2 = tryDirectionalCascade(frame.cascadeMats[2], world, normal, texel, inset, ${c3 ? 'count == 3u' : 'true'});
      if (h2.ok) {
        layer = 2u;
        inner = h2.coord;${
          c3
            ? `
        if (count > 3u && h2.margin < blend) {
          fade = 1.0 - smoothstep(0.0, blend, h2.margin);
          let h3 = tryDirectionalCascade(frame.cascadeMats[3], world, normal, texel, inset, true);
          if (h3.ok) { next = 3u; outer = h3.coord; }
        }`
            : ''
        }
      }${
        c3
          ? ` else if (count > 3u) {
        let h3 = tryDirectionalCascade(frame.cascadeMats[3], world, normal, texel, inset, true);
        if (h3.ok) {
          layer = 3u;
          inner = h3.coord;
        }
      }`
          : ''
      }
    }`
        : ''
    }
  }`
      : ''
  }
  if (layer == count) { return 1.0; }
  let light = filterDirectionalShadow(layer, inner, filterKind, softness, shadowSize);
  if (next == count) { return light; }
  return mix(light, filterDirectionalShadow(next, outer, filterKind, softness, shadowSize), fade);
}
${filterFn}
${atlasShadows}
`
}

const shadows = directionalShadowsWGSL()

/** on-demand modules are handed this, since importing it would move it out of the renderer's chunk */
export const lightingWGSL = {
  structs,
  shadows,
  directionalShadows: directionalShadowsWGSL,
}
export type LightingWGSL = typeof lightingWGSL
