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

const shadows = /* wgsl */ `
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

/** on-demand modules are handed this, since importing it would move it out of the renderer's chunk */
export const lightingWGSL = { structs, shadows }
export type LightingWGSL = typeof lightingWGSL
