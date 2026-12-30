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
  projectionOffset: vec2f,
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

  let cell = vec2f(2.0 / f32(${CLUSTER_X}), 2.0 / f32(${CLUSTER_Y}));
  let lo = vec2f(f32(cx), f32(${CLUSTER_Y}u - 1u - cy)) * cell - vec2f(1.0) + params.projectionOffset;
  let hi = lo + cell;

  var minP: vec3f;
  var maxP: vec3f;
  if (params.orthoHeight > 0.0) {
    let extent = vec2f(params.aspect, 1.0) * (params.orthoHeight * 0.5);
    minP = vec3f(lo * extent, -zFar);
    maxP = vec3f(hi * extent, -zNear);
  } else {
    let slope = vec2f(params.aspect, 1.0) * params.tanHalfFov;
    minP = vec3f(min(lo * zNear, lo * zFar) * slope, -zFar);
    maxP = vec3f(max(hi * zNear, hi * zFar) * slope, -zNear);
  }

  let boxCenter = (minP + maxP) * 0.5;
  let boxRadius = length(maxP - boxCenter) + 1e-4;
  let base = cid * params.maxPerCluster;
  var count = 0u;
  for (var i = 0u; i < params.lightCount; i++) {
    let pr = lights[i].posRange;
    let vp = (params.view * vec4f(pr.xyz, 1.0)).xyz;
    let r = pr.w;
    let closest = clamp(vp, minP, maxP);
    let d = vp - closest;
    if (dot(d, d) <= r * r) {
      let ok = lights[i].outerKindShadowLayers;
      if (ok.y == 1u) {
        let outerCos = bitcast<f32>(ok.x);
        if (outerCos > 0.0) {
          let vd = (params.view * vec4f(lights[i].dirInner.xyz, 0.0)).xyz;
          let outerSin = sqrt(max(0.0, 1.0 - outerCos * outerCos));
          let v = boxCenter - vp;
          let v1Len = dot(v, vd);
          let distClosest = outerCos * sqrt(max(dot(v, v) - v1Len * v1Len, 0.0)) - v1Len * outerSin;
          if (distClosest > boxRadius || v1Len > boxRadius + r || v1Len < -boxRadius) { continue; }
        }
      }
      if (count < params.maxPerCluster) {
        clusterIndices[base + count] = i;
        count++;
      }
    }
  }
  clusterCounts[cid] = count;
}
`
