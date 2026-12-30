var e=16,t=9,r=24,a=3456,o=`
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
  if (cid >= 3456u) { return; }
  let cx = cid % 16u;
  let cy = (cid / 16u) % 9u;
  let cz = cid / (16u * 9u);

  let zRatio = params.far / max(params.near, 0.001);
  let zNear = params.near * pow(zRatio, f32(cz) / f32(24));
  let zFar = params.near * pow(zRatio, f32(cz + 1u) / f32(24));

  let cell = vec2f(2.0 / f32(16), 2.0 / f32(9));
  let lo = vec2f(f32(cx), f32(9u - 1u - cy)) * cell - vec2f(1.0) + params.projectionOffset;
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
`;export{a as CLUSTER_COUNT,e as CLUSTER_X,t as CLUSTER_Y,r as CLUSTER_Z,o as clusterShader};
