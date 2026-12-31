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

  let near = max(params.near, 0.001);
  let far = max(params.far, near + 1.0);
  let cNear = min(max(near, 0.35), max(far * 0.25, near));
  let cFar = max(min(far, 96.0), cNear + 1.0);
  let zRatio = cFar / cNear;
  let zNear = select(cNear * pow(zRatio, f32(cz) / f32(${CLUSTER_Z})), min(params.near, cNear), cz == 0u);
  let zFar = select(cNear * pow(zRatio, f32(cz + 1u) / f32(${CLUSTER_Z})), max(params.far, cFar), cz == ${CLUSTER_Z - 1}u);

  let cell = vec2f(2.0 / f32(${CLUSTER_X}), 2.0 / f32(${CLUSTER_Y}));
  let lo = vec2f(f32(cx), f32(${CLUSTER_Y}u - 1u - cy)) * cell - vec2f(1.0) + params.projectionOffset;
  let hi = lo + cell;

  var minP: vec3f;
  var maxP: vec3f;
  var boxCenter: vec3f;
  var boxRadius: f32;
  var nL = vec2f(0.0);
  var nR = vec2f(0.0);
  var nB = vec2f(0.0);
  var nT = vec2f(0.0);
  if (params.orthoHeight > 0.0) {
    let extent = vec2f(params.aspect, 1.0) * (params.orthoHeight * 0.5);
    minP = vec3f(lo * extent, -zFar);
    maxP = vec3f(hi * extent, -zNear);
    boxCenter = (minP + maxP) * 0.5;
    boxRadius = length(maxP - boxCenter) + 1e-4;
  } else {
    let slope = vec2f(params.aspect, 1.0) * params.tanHalfFov;
    let loS = lo * slope;
    let hiS = hi * slope;
    minP = vec3f(min(loS * zNear, loS * zFar), -zFar);
    maxP = vec3f(max(hiS * zNear, hiS * zFar), -zNear);
    let zMid = 0.5 * (zNear + zFar);
    let midXY = 0.5 * (loS + hiS) * zMid;
    boxCenter = vec3f(midXY, -zMid);
    let dz = 0.5 * (zFar - zNear);
    let dNear = max(abs(loS * zNear - midXY), abs(hiS * zNear - midXY));
    let dFar = max(abs(loS * zFar - midXY), abs(hiS * zFar - midXY));
    boxRadius = sqrt(max(dot(dNear, dNear), dot(dFar, dFar)) + dz * dz) + 1e-4;
    nL = vec2f(1.0, loS.x) * inverseSqrt(1.0 + loS.x * loS.x);
    nR = vec2f(-1.0, -hiS.x) * inverseSqrt(1.0 + hiS.x * hiS.x);
    nB = vec2f(1.0, loS.y) * inverseSqrt(1.0 + loS.y * loS.y);
    nT = vec2f(-1.0, -hiS.y) * inverseSqrt(1.0 + hiS.y * hiS.y);
  }
  let base = cid * params.maxPerCluster;
  var count = 0u;
  for (var i = 0u; i < params.lightCount; i++) {
    let pr = lights[i].posRange;
    let vp = (params.view * vec4f(pr.xyz, 1.0)).xyz;
    let r = pr.w;
    let closest = clamp(vp, minP, maxP);
    let d = vp - closest;
    if (dot(d, d) <= r * r) {
      if (params.orthoHeight <= 0.0) {
        if (dot(vp.xz, nL) < -r || dot(vp.xz, nR) < -r || dot(vp.yz, nB) < -r || dot(vp.yz, nT) < -r) { continue; }
      }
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
