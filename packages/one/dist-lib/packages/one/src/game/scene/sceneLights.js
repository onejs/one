var s=(t,e)=>t.replace(new RegExp(`\\b(?:${e.join("|")})\\b`,"g"),"scene_$&"),o=({structs:t,shadows:e})=>s(`
${t}
@group(2) @binding(0) var<uniform> frame: Frame;
@group(2) @binding(1) var<storage, read> lights: array<GpuLight>;
@group(2) @binding(2) var shadowMap: texture_depth_2d_array;
@group(2) @binding(3) var shadowSampler: sampler_comparison;
@group(2) @binding(4) var shadowAtlas: texture_depth_2d;
@group(2) @binding(5) var<storage, read> atlasTiles: array<GpuAtlasTile>;
${e}
struct Light { direction: vec3f, color: vec3f, shadow: f32 }

fn lightCount() -> u32 {
  return u32(frame.renderParams.z) + u32(frame.renderParams.w);
}

// a point has no normal, so shadows are biased toward the light
fn light(index: u32, world: vec3f) -> Light {
  let suns = u32(frame.renderParams.z);
  if (index >= lightCount()) { return Light(vec3f(0.0, 1.0, 0.0), vec3f(0.0), 0.0); }
  if (index < suns) {
    let sun = frame.dirLights[index];
    let toSun = sun.dirIlluminance.xyz;
    var lit = 1.0;
    if (index == 0u) { lit = sampleDirectionalShadow(world, toSun); }
    return Light(toSun, sun.colorAngular.rgb * sun.dirIlluminance.w, lit);
  }
  let source = lights[index - suns];
  let offset = source.posRange.xyz - world;
  let distSq = dot(offset, offset);
  let clampedDistSq = max(distSq, 1e-4);
  let range = source.posRange.w;
  let rangeSq = range * range;
  if (range <= 0.0 || clampedDistSq >= rangeSq) {
    return Light(vec3f(0.0, 1.0, 0.0), vec3f(0.0), 1.0);
  }
  let toward = offset * inverseSqrt(clampedDistSq);
  let kind = source.outerKindShadowLayers.y;
  var cone = 1.0;
  var softness = 0.01;
  if (kind == 1u) {
    cone = smoothstep(bitcast<f32>(source.outerKindShadowLayers.x), source.dirInner.w, dot(-toward, source.dirInner.xyz));
  } else if (kind >= 2u) {
    // a rectangle, seen as one point at its middle
    let q = source.dirInner;
    let face = vec3f(0.0, 0.0, 1.0);
    let cosine = dot(-toward, face + 2.0 * cross(q.xyz, cross(q.xyz, face) + q.w * face));
    cone = select(4.0 * max(0.0, cosine), 2.0 * abs(cosine), kind == 3u);
    let halfSize = vec2f(bitcast<f32>(source.outerKindShadowLayers.x), bitcast<f32>(source.outerKindShadowLayers.z));
    softness = max(softness, dot(halfSize, halfSize) / 3.0);
  }
  let r2 = clampedDistSq / rangeSq;
  let window = clamp(1.0 - r2 * r2, 0.0, 1.0);
  let color = source.colorIntensity.rgb * (source.colorIntensity.w / (4.0 * 3.14159265359))
    * (window * window / (distSq + softness)) * cone;
  var lit = 1.0;
  let slot = source.outerKindShadowLayers.z;
  if (slot > 0u && kind < 2u && cone > 0.0) {
    lit = sampleAtlasShadow(select(slot - 1u + cubeFaceIndex(-toward), slot - 1u, kind == 1u), world, toward);
  }
  return Light(toward, color, lit);
}
`,["DirLight","GpuLight","GpuAtlasTile","Frame","Light","frame","lights","shadowMap","shadowSampler","shadowAtlas","atlasTiles","sampleDirectionalShadow","sampleAtlasShadow","cubeFaceIndex","lightCount","light"]),a=new WeakMap;function l(t,e,n){if(!n)return e?[e]:[];let i=a.get(t);if(!i){let r=GPUShaderStage.COMPUTE|GPUShaderStage.FRAGMENT;i={empty:t.createBindGroupLayout({entries:[]}),lights:t.createBindGroupLayout({entries:[{binding:0,visibility:r,buffer:{}},{binding:1,visibility:r,buffer:{type:"read-only-storage"}},{binding:2,visibility:r,texture:{sampleType:"depth",viewDimension:"2d-array"}},{binding:3,visibility:r,sampler:{type:"comparison"}},{binding:4,visibility:r,texture:{sampleType:"depth"}},{binding:5,visibility:r,buffer:{type:"read-only-storage"}}]})},a.set(t,i)}return[e??i.empty,i.lights]}var d=t=>({withLights(e){let n=e.includes("scene_light");return{lights:n,code:n?e+o(t):e}},groupsWithLights:l});export{d as sceneLights};
