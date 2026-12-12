function m(a){return typeof a=="object"&&a!==null&&"subscribe"in a}function b(a,u,c,o=!1){let s=c==="content"?12:8,t=Object.entries(u??{}).map(([r,e],n)=>{if(!/^[a-zA-Z][a-zA-Z0-9_]*$/.test(r)||/^(resolution|time|pointer|content)$/.test(r))throw new Error(`Invalid One shader uniform name "${r}"`);let l=m(e)?()=>e.get():()=>e,d=l(),i=typeof d=="number"?1:d.length,v=i===1?"f32":`vec${i}f`;return{name:r,type:v,read:l,input:e,components:i,offset:s+n*4}}),f=new Float32Array(s+t.length*4+(o==="external"?12:o?20:0));return{wgsl:`
struct OneUniforms {
  resolution: vec2f,
  pointer: vec2f,
  @size(16) time: f32,
  ${c==="content"?"content: vec4f,":""}
  ${t.map(({name:r,type:e})=>`@size(16) ${r}: ${e},`).join(`
  `)}
  ${o==="external"?"_oneFrame: vec4f, _oneCrop: vec4f, _oneFrameFlags: vec4f,":o?"_oneFrame: vec4f, _oneCrop: vec4f, _oneRange: vec4f, _oneMatrix: vec4f, _oneFrameFlags: vec4f,":""}
}
@group(0) @binding(0) var<uniform> uniforms: OneUniforms;
${c==="none"?"":o==="external"?`
@group(0) @binding(1) var oneFrame: texture_2d<f32>;
@group(0) @binding(2) var oneFrameSampler: sampler;
fn sample_content(point: vec2f) -> vec4f {
  let inside = (point - uniforms.content.xy) / uniforms.content.zw;
  if (any(inside < vec2f(0)) || any(inside > vec2f(1))) { return vec4f(0); }
  let frame = uniforms._oneFrame;
  let local = (point - frame.xy) / frame.zw;
  if (any(local < vec2f(0)) || any(local > vec2f(1))) { return vec4f(0); }
  var coord = uniforms._oneCrop.xy + local * uniforms._oneCrop.zw;
  if (uniforms._oneFrameFlags.y > 0.0) { coord.x = 1.0 - coord.x; }
  switch (i32(uniforms._oneFrameFlags.x)) {
    case 90: { coord = vec2f(coord.y, 1.0 - coord.x); }
    case 180: { coord = vec2f(1.0) - coord; }
    case 270: { coord = vec2f(1.0 - coord.y, coord.x); }
    default: {}
  }
  return textureSampleLevel(oneFrame, oneFrameSampler, coord, 0.0);
}
`:`
@group(0) @binding(1) var oneBackdrop: texture_2d<f32>;
fn sample_backdrop(uv: vec2f) -> vec4f {
  let size = vec2f(textureDimensions(oneBackdrop));
  let rgba = textureLoad(oneBackdrop, vec2i(clamp(uv * size, vec2f(0), size - 1)), 0);
  return vec4f(rgba.rgb / select(1.0, rgba.a, rgba.a > 0), rgba.a);
}
`}${c==="content"&&o!=="external"?`
${o?`
@group(0) @binding(2) var oneFrameY: texture_2d<f32>;
@group(0) @binding(3) var oneFrameUV: texture_2d<f32>;
@group(0) @binding(4) var oneFrameOverlay: texture_2d<f32>;

fn oneSampleFramePlane(plane: texture_2d<f32>, uv: vec2f) -> vec4f {
  let size = vec2f(textureDimensions(plane));
  return textureLoad(plane, vec2i(clamp(uv * size, vec2f(0), size - 1)), 0);
}
`:""}
fn sample_content(point: vec2f) -> vec4f {
  let inside = (point - uniforms.content.xy) / uniforms.content.zw;
  if (any(inside < vec2f(0)) || any(inside > vec2f(1))) { return vec4f(0); }
  ${o?`
  var stacked = vec4f(0);
  let frame = uniforms._oneFrame;
  if (all(frame.zw > vec2f(0))) {
    let local = (point - frame.xy) / frame.zw;
    if (all(local >= vec2f(0)) && all(local <= vec2f(1))) {
      let coord = uniforms._oneCrop.xy + local * uniforms._oneCrop.zw;
      let range = uniforms._oneRange;
      let y = (oneSampleFramePlane(oneFrameY, coord).r - range.x) * range.y;
      let cbcr = (oneSampleFramePlane(oneFrameUV, coord).rg - vec2f(range.z)) * range.w;
      let coeff = uniforms._oneMatrix;
      let color = clamp(vec3f(y + coeff.x * cbcr.y, y - dot(coeff.yz, cbcr), y + coeff.w * cbcr.x),
        vec3f(0), vec3f(1));
      let opacity = uniforms._oneFrameFlags.x;
      stacked = vec4f(color * opacity, opacity);
    }
  }
  if (stacked.a < 1.0) {
    let under = sample_backdrop(point);
    stacked += vec4f(under.rgb * under.a, under.a) * (1.0 - stacked.a);
  }
  if (uniforms._oneFrameFlags.y > 0.0) {
    let over = oneSampleFramePlane(oneFrameOverlay, point);
    stacked = over + stacked * (1.0 - over.a);
  }
  return vec4f(stacked.rgb / select(1.0, stacked.a, stacked.a > 0), stacked.a);
  `:"return sample_backdrop(point);"}
}
`:""}
struct OneVertex {
  @builtin(position) position: vec4f,
  @location(0) uv: vec2f,
}
@vertex fn oneVertex(@builtin(vertex_index) index: u32) -> OneVertex {
  let corners = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
  let p = corners[index];
  return OneVertex(vec4f(p, 0, 1), vec2f(p.x + 1, 1 - p.y) * 0.5);
}
@fragment fn oneFragment(vertex: OneVertex) -> @location(0) vec4f {
  let rgba = shade(vertex.uv);
  return vec4f(rgba.rgb * rgba.a, rgba.a);
}
${a}`,data:f,fields:t,sample(){for(let{read:r,offset:e}of t){let n=r();typeof n=="number"?f[e]=n:f.set(n,e)}},subscribe(r){let e=t.flatMap(({input:n})=>m(n)?[n.subscribe(r)]:[]);return()=>e.forEach(n=>n())}}}export{m as reactive,b as shaderProgram};
