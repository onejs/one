import{hdrFormat as m}from"./post.js";import{viewPointWGSL as y}from"./screenDepth.js";import{unrollLoops as d}from"./unrollLoops.js";import{billboardBit as x,entityIndexMask as g}from"./visibility.js";var n=e=>`
struct MotionFrame { previousViewProjection: mat4x4f, ${e?"jitter: vec4f":""} }
fn cameraJitter() -> vec2f { return ${e?"motion.jitter.xy":"vec2f(0.0)"}; }`,b=e=>`
${n(e)}
@group(3) @binding(0) var<uniform> motion: MotionFrame;
@group(3) @binding(1) var<storage, read> previousPose: array<f32>;
@group(3) @binding(2) var<storage, read> entityIds: array<u32>;

struct MotionVertex {
  @builtin(position) clip: vec4f,
  @location(0) previousClip: vec4f,
  @location(1) steadyClip: vec4f,
}

@vertex fn motionVertex(in: VertexIn, @builtin(instance_index) instance: u32) -> MotionVertex {
  let v = geometryVertex(in, instance);
  let entity = v.entityFlags & ${g}u;
  let capacity = u32(frame.renderParams.y);
  let p = entity * 3u;
  let r = capacity * 3u + entity * 4u;
  let s = capacity * 7u + p;
  let previousScale = vec3f(previousPose[s], previousPose[s + 1u], previousPose[s + 2u]);
  var prior = v.world;
  if (entityIds[entity] == bitcast<u32>(previousPose[capacity * 12u + entity]) && all(abs(previousScale) > vec3f(0.00001))) {
    let currentScale = vec3At(capacity * 7u, entity);
    let safeScale = select(vec3f(1.0), currentScale, abs(currentScale) > vec3f(0.00001));
    let previousPosition = vec3f(previousPose[p], previousPose[p + 1u], previousPose[p + 2u]);
    let offset = v.world - vec3At(0u, entity);
    if ((v.entityFlags & ${x}u) != 0u) {
      let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
      let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
      let facing = mat3x3f(right, up, cross(right, up));
      prior = previousPosition + facing * ((transpose(facing) * offset) * previousScale / safeScale);
    } else {
      let rotation = vec4At(capacity * 3u, entity);
      let unrotated = rotate(vec4f(-rotation.xyz, rotation.w), offset);
      let oldRotation = vec4f(previousPose[r], previousPose[r + 1u], previousPose[r + 2u], previousPose[r + 3u]);
      prior = previousPosition + rotate(oldRotation, unrotated * previousScale / safeScale);
    }
  }
  return MotionVertex(v.clip, motion.previousViewProjection * vec4f(prior, 1.0),
    vec4f(v.clip.xy - cameraJitter() * v.clip.w, v.clip.zw));
}

// the movement itself, because a half float holds a position to a quarter of a pixel only
@fragment fn motionVector(in: MotionVertex) -> @location(0) vec4f {
  if (in.previousClip.w <= 0.00001) { return vec4f(0.0); }
  let shift = in.previousClip.xy / in.previousClip.w - in.steadyClip.xy / in.steadyClip.w;
  return vec4f(clamp(shift, vec2f(-4.0), vec2f(4.0)), 1.0, 1.0);
}
`,w=e=>`
${n(e)}
@group(1) @binding(0) var<uniform> motion: MotionFrame;
@group(1) @binding(1) var movement: texture_2d<f32>;

${y}

fn boundedPixel(pixel: vec2f) -> vec2i {
  return vec2i(clamp(pixel, frame.region.xy, frame.region.xy + frame.region.zw - 1.0));
}

fn motionVectorAt(pixel: vec2f, depthValue: f32) -> vec2f {
  let hit = textureLoad(movement, boundedPixel(pixel), 0);
  let viewport = frame.region.zw;
  let uv = (pixel - frame.region.xy) / viewport;
  let ndc = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  var previousNdc = ndc;
  if (hit.z > 0.0) {
    previousNdc = ndc + hit.xy / hit.z;
  } else {
    let z = vec4f(frame.eye.w, frame.right.w, frame.up.w, frame.forward.w);
    let view = viewPoint(ndc, depthValue, frame.timeWeight, z, frame.params.z > 0.0);
    let world = frame.eye.xyz + view.x * frame.right.xyz + view.y * frame.up.xyz + view.z * frame.forward.xyz;
    let clip = motion.previousViewProjection * vec4f(world, 1.0);
    if (clip.w <= 0.00001) { return vec2f(0.0); }
    previousNdc = clip.xy / clip.w + cameraJitter();
  }
  let velocity = (previousNdc - ndc) * viewport * vec2f(0.5, -0.5) * frame.params.w;
  let limit = min(32.0, 0.06 * min(viewport.x, viewport.y));
  return velocity * min(1.0, limit / max(length(velocity), 0.001));
}

@fragment fn motionBlur(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let xy = position.xy;
  let pixel = vec2i(xy);
  let center = textureLoad(source, pixel, 0);
  if (any(xy < frame.region.xy) || any(xy >= frame.region.xy + frame.region.zw)) { return center; }
  let depthValue = textureLoad(depth, pixel, 0);
  let velocity = motionVectorAt(xy, depthValue);
  let radius = length(velocity);
  if (radius < 0.75) { return center; }
  let taps = min(12u, u32(ceil(radius)));
  var sum = center;
  var weight = 1.0;
  for (var i = 1u; i <= taps; i++) {
    let t = f32(i) / f32(taps + 1u);
    let at = boundedPixel(xy + velocity * t);
    let sampleDepth = textureLoad(depth, at, 0);
    let visible = 1.0 - smoothstep(0.0, max(0.0001, (1.0 - depthValue) * 0.2), abs(sampleDepth - depthValue));
    let contribution = (1.0 - t * 0.5) * visible;
    sum += contribution * textureLoad(source, at, 0);
    weight += contribution;
  }
  return sum / weight;
}
`;async function L(e,a,t){let i=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.VERTEX,buffer:{type:"uniform"}},{binding:1,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}},{binding:2,visibility:GPUShaderStage.VERTEX,buffer:{type:"read-only-storage"}}]}),l=e.createBindGroupLayout({entries:[]}),r=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}}]});return{blur:await a.postPipeline("motionBlur",w(t),[r]),input:r,vertices:i,material(u,p,c,s,f,v){let o=e.createShaderModule({code:d(u+b(t))});return{layout:e.createPipelineLayout({bindGroupLayouts:[p,c,l,i]}),vertex:{module:o,entryPoint:"motionVertex",buffers:s},fragment:{module:o,entryPoint:"motionVector",targets:[{format:m}]},primitive:{topology:"triangle-list",cullMode:f?"none":"back"},depthStencil:{format:"depth32float",depthWriteEnabled:!1,depthCompare:"equal"},multisample:{count:v}}}}}export{L as motionGpu};
