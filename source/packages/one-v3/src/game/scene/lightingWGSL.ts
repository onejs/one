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
  let filterKind = u32(frame.sunShadowMeta.y);
  let softness = frame.sunShadowParams.w * texel * select(1.5, 1.0, filterKind == 2u);
  let blend = clamp(frame.sunShadowMeta.z, 0.0, 1.0) * 0.5;
  let inset = texel + select(0.0, softness, filterKind != 0u);
  // keep filter taps outside the selection loop, which webkit leaves rolled.
  var layer = count;
  var next = count;
  var inner = vec4f(0.0);
  var outer = vec4f(0.0);
  var fade = 0.0;
  for (var index = 0u; index < count; index++) {
    // one texel in world units, then in the depth range of this orthographic projection.
    let ortho = frame.cascadeMats[index];
    let x = vec3f(ortho[0].x, ortho[1].x, ortho[2].x);
    let worldTexel = 2.0 * texel * inverseSqrt(dot(x, x));
    let p = ortho * vec4f(world + normal * (frame.sunShadowParams.z * worldTexel), 1.0);
    let ndc = p.xyz / p.w;
    let uv = ndc.xy * vec2f(0.5, -0.5) + 0.5;
    let last = index + 1u == count;
    let border = abs(uv - 0.5);
    let margin = 0.5 - max(border.x, border.y) - select(inset, 0.0, last);
    if (margin < 0.0 || ndc.z < 0.0 || ndc.z > 1.0) { continue; }
    let d = vec3f(ortho[0].z, ortho[1].z, ortho[2].z);
    let depthTexel = worldTexel * length(d);
    let coord = vec4f(uv, ndc.z - frame.sunShadowParams.y * depthTexel, depthTexel);
    if (layer != count) {
      next = index;
      outer = coord;
      break;
    }
    layer = index;
    inner = coord;
    if (last || margin >= blend) { break; }
    fade = 1.0 - smoothstep(0.0, blend, margin);
  }
  if (layer == count) { return 1.0; }
  let light = filterDirectionalShadow(layer, inner, filterKind, softness, shadowSize);
  if (next == count) { return light; }
  return mix(light, filterDirectionalShadow(next, outer, filterKind, softness, shadowSize), fade);
}

fn filterDirectionalShadow(layer: u32, coord: vec4f, filterKind: u32, softness: f32, shadowSize: f32) -> f32 {
  let uv = coord.xy;
  let z = coord.z;
  let depthTexel = coord.w;
  let texel = 1.0 / shadowSize;
  let angle = frame.dirLights[0].colorAngular.w;
  if (filterKind == 0u || softness <= 0.0 || (filterKind == 2u && angle <= 0.0)) {
    return textureSampleCompareLevel(shadowMap, shadowSampler, uv, i32(layer), z);
  }
  if (filterKind == 2u) {
    var radius = softness;
    // at one texel or less a blocker search cannot change the filter radius.
    if (softness > texel) {
      var gaps = 0.0;
      var hits = 0.0;
      let offsets = array<vec2f, 5>(vec2f(0.0), vec2f(0.92, 0.38), vec2f(-0.92, -0.38), vec2f(-0.38, 0.92), vec2f(0.38, -0.92));
      for (var i = 0; i < 5; i++) {
        let at = clamp(uv + offsets[i] * softness, vec2f(0.0), vec2f(1.0 - texel));
        let depth = textureLoad(shadowMap, vec2i(at * shadowSize), i32(layer), 0);
        gaps += max(0.0, z - depth);
        hits += select(0.0, 1.0, depth < z);
      }
      if (hits == 0.0) {
        return textureSampleCompareLevel(shadowMap, shadowSampler, uv, i32(layer), z);
      }
      // angular diameter times mean blocker distance gives the penumbra width.
      let cone = gaps / hits * angle * 0.5 / depthTexel;
      radius = min(softness, texel * sqrt(1.0 + cone * cone));
    }
    // these three pairs and the centre project to seven even steps on both texel axes.
    let u = vec2f(0.6, 0.2) * radius;
    let v = u.yx;
    let taps = array<vec2f, 3>(u, v, v - u);
    var sum = textureSampleCompareLevel(shadowMap, shadowSampler, uv, i32(layer), z);
    for (var j = 0; j < 3; j++) {
      sum += textureSampleCompareLevel(shadowMap, shadowSampler, uv + taps[j], i32(layer), z);
      sum += textureSampleCompareLevel(shadowMap, shadowSampler, uv - taps[j], i32(layer), z);
    }
    return sum / 7.0;
  }
  let stepX = vec2f(softness, 0.0);
  let stepY = vec2f(-stepX.y, stepX.x);
  var sum = 0.0;
  for (var x = -1; x <= 1; x++) {
    for (var y = -1; y <= 1; y++) {
      sum += textureSampleCompareLevel(shadowMap, shadowSampler, uv + f32(x) * stepX + f32(y) * stepY, i32(layer), z);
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
