export const CLUSTER_X = 16
export const CLUSTER_Y = 9
export const CLUSTER_Z = 24
export const CLUSTER_COUNT = CLUSTER_X * CLUSTER_Y * CLUSTER_Z

/** GPU compute shader assigning all point & spot lights to view-space frustum clusters */
export const clusterShader = /* wgsl */ `
struct GpuLight {
  posRange: vec4f,
  colorIntensity: vec4f,
  dirInner: vec4f,
  outerKindShadowLayers: vec4u,
}

struct ClusterParams {
  view: mat4x4f,
  near: f32,
  far: f32,
  tanHalfFov: f32,
  aspect: f32,
  lightCount: u32,
  maxPerCluster: u32,
  orthoHeight: f32,
  _pad: u32,
}

@group(0) @binding(0) var<uniform> params: ClusterParams;
@group(0) @binding(1) var<storage, read> lights: array<GpuLight>;
@group(0) @binding(2) var<storage, read_write> clusterCounts: array<u32>;
@group(0) @binding(3) var<storage, read_write> clusterIndices: array<u32>;

@compute @workgroup_size(64) fn assign(@builtin(global_invocation_id) gid: vec3u) {
  let cid = gid.x;
  if (cid >= ${CLUSTER_COUNT}u) { return; }
  let cx = cid % ${CLUSTER_X}u;
  let cy = (cid / ${CLUSTER_X}u) % ${CLUSTER_Y}u;
  let cz = cid / (${CLUSTER_X}u * ${CLUSTER_Y}u);

  let zRatio = params.far / max(params.near, 0.001);
  let zNear = params.near * pow(zRatio, f32(cz) / f32(${CLUSTER_Z}));
  let zFar = params.near * pow(zRatio, f32(cz + 1u) / f32(${CLUSTER_Z}));

  let u0 = (f32(cx) / f32(${CLUSTER_X})) * 2.0 - 1.0;
  let u1 = (f32(cx + 1u) / f32(${CLUSTER_X})) * 2.0 - 1.0;
  let v0 = 1.0 - (f32(cy + 1u) / f32(${CLUSTER_Y})) * 2.0;
  let v1 = 1.0 - (f32(cy) / f32(${CLUSTER_Y})) * 2.0;

  var minP: vec3f;
  var maxP: vec3f;
  if (params.orthoHeight > 0.0) {
    let hh = params.orthoHeight * 0.5;
    let hw = hh * params.aspect;
    minP = vec3f(u0 * hw, v0 * hh, -zFar);
    maxP = vec3f(u1 * hw, v1 * hh, -zNear);
  } else {
    let hyNear = zNear * params.tanHalfFov;
    let hxNear = hyNear * params.aspect;
    let hyFar = zFar * params.tanHalfFov;
    let hxFar = hyFar * params.aspect;
    minP = vec3f(min(u0 * hxNear, u0 * hxFar), min(v0 * hyNear, v0 * hyFar), -zFar);
    maxP = vec3f(max(u1 * hxNear, u1 * hxFar), max(v1 * hyNear, v1 * hyFar), -zNear);
  }

  let base = cid * params.maxPerCluster;
  var count = 0u;
  for (var i = 0u; i < params.lightCount; i++) {
    let l = lights[i];
    let vp = (params.view * vec4f(l.posRange.xyz, 1.0)).xyz;
    let r = l.posRange.w;
    let closest = clamp(vp, minP, maxP);
    let d = vp - closest;
    if (dot(d, d) <= r * r) {
      if (count < params.maxPerCluster) {
        clusterIndices[base + count] = i;
        count++;
      }
    }
  }
  clusterCounts[cid] = count;
}
`
