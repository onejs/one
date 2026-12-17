import{unrollLoops as y}from"./unrollLoops.js";var P="rgba16float";function F(n,t){return t&&n.features.has("rg11b10ufloat-renderable")?"rg11b10ufloat":P}var G=`
struct PostUniform {
  threshold: f32,
  knee: f32,
  bloomIntensity: f32,
  bloomRadius: f32,
  exposure: f32,
  tonemapCurve: u32,
  bloomEnabled: u32,
  _pad: u32,
  grade: vec4f,
  lift: vec4f,
  gamma: vec4f,
  gain: vec4f,
  vignette: vec4f,
  grain: vec4f,
  region: vec4f,
}

@group(0) @binding(0) var scene: texture_2d<f32>;
@group(0) @binding(1) var linearSampler: sampler;
@group(0) @binding(2) var nearGlow: texture_2d<f32>;
@group(0) @binding(3) var farGlow: texture_2d<f32>;
@group(0) @binding(4) var<uniform> post: PostUniform;
@group(1) @binding(0) var colorLut: texture_3d<f32>;
@group(1) @binding(1) var lutSampler: sampler;

struct Screen {
  @builtin(position) position: vec4f,
  @location(0) uv: vec2f,
}

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> Screen {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return Screen(vec4f(p * 2.0 - 1.0, 0.0, 1.0), vec2f(p.x, 1.0 - p.y));
}

fn bright(rgb: vec3f) -> vec3f {
  let exposed = rgb * post.exposure;
  let peak = max(exposed.r, max(exposed.g, exposed.b));
  let soft = clamp(peak - post.threshold + post.knee, 0.0, 2.0 * post.knee);
  let softTerm = (soft * soft) / max(4.0 * post.knee, 0.0001);
  let contrib = max(softTerm, peak - post.threshold) / max(peak, 0.0001);
  return exposed * max(contrib, 0.0);
}

fn inRegion(uv: vec2f) -> bool {
  return all(uv >= post.region.xy) && all(uv < post.region.xy + post.region.zw);
}

@fragment fn extract(in: Screen) -> @location(0) vec4f {
  if (!inRegion(in.uv)) { return vec4f(0.0); }
  let pixel = (1.4 * post.bloomRadius) / vec2f(textureDimensions(scene));
  var glow = vec3f(0.0);
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      let weight = f32((2 - abs(x)) * (2 - abs(y))) / 16.0;
      let uv = in.uv + pixel * vec2f(f32(x), f32(y));
      if (inRegion(uv)) { glow += bright(textureSampleLevel(scene, linearSampler, uv, 0.0).rgb) * weight; }
    }
  }
  return vec4f(glow, 1.0);
}

@fragment fn spread(in: Screen) -> @location(0) vec4f {
  let pixel = (1.7 * post.bloomRadius) / vec2f(textureDimensions(scene));
  var glow = vec3f(0.0);
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      let weight = f32((2 - abs(x)) * (2 - abs(y))) / 16.0;
      glow += textureSampleLevel(scene, linearSampler, in.uv + pixel * vec2f(f32(x), f32(y)), 0.0).rgb * weight;
    }
  }
  return vec4f(glow, 1.0);
}

fn tonemapAces(x: vec3f) -> vec3f {
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), vec3f(0.0), vec3f(1.0));
}

fn agxDefaultContrastApprox(x: vec3f) -> vec3f {
  let x2 = x * x;
  let x4 = x2 * x2;
  return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}

fn tonemapAgx(val: vec3f) -> vec3f {
  let agxMat = mat3x3f(
    vec3f(0.842479062253094, 0.0423282422610123, 0.0423756549057051),
    vec3f(0.0784335999999992, 0.878468636469772, 0.0784336),
    vec3f(0.0792237451477643, 0.0791661274605434, 0.879142973793104),
  );
  let agxMatInv = mat3x3f(
    vec3f(1.19687900512017, -0.0528968517574562, -0.0529716355144438),
    vec3f(-0.0980208811401368, 1.15190312990417, -0.0980434501171241),
    vec3f(-0.0990297440797205, -0.0989611768448433, 1.15107367264116),
  );
  var v = agxMat * max(val, vec3f(0.0));
  let minEv = -12.47393;
  let maxEv = 4.026069;
  v = clamp(log2(max(v, vec3f(1e-10))), vec3f(minEv), vec3f(maxEv));
  v = (v - minEv) / (maxEv - minEv);
  v = agxDefaultContrastApprox(v);
  // the sigmoid's output is display-encoded; grading and the output encode take linear
  return pow(clamp(agxMatInv * v, vec3f(0.0), vec3f(1.0)), vec3f(2.2));
}

fn tonemapKhronos(color: vec3f) -> vec3f {
  let startCompression = 0.8 - 0.04;
  let desaturation = 0.15;
  let x = min(color.r, min(color.g, color.b));
  let offset = select(0.04, x - 6.25 * x * x, x < 0.08);
  var c = color - offset;
  let peak = max(c.r, max(c.g, c.b));
  if (peak < startCompression) { return clamp(c, vec3f(0.0), vec3f(1.0)); }
  let d = 1.0 - startCompression;
  let newPeak = 1.0 - d * d / (peak + d - startCompression);
  c *= newPeak / peak;
  let g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
  return clamp(mix(c, vec3f(newPeak), g), vec3f(0.0), vec3f(1.0));
}

fn tonemap(rgb: vec3f, curve: u32) -> vec3f {
  if (curve == 1u) { return tonemapAgx(rgb); }
  if (curve == 2u) { return tonemapKhronos(rgb); }
  if (curve == 3u) { return rgb / (vec3f(1.0) + rgb); }
  if (curve == 4u) { return clamp(rgb, vec3f(0.0), vec3f(1.0)); }
  return tonemapAces(rgb);
}

fn bloomAt(uv: vec2f) -> vec3f {
  if (post.bloomEnabled != 0u && post.bloomIntensity > 0.0 && inRegion(uv)) {
    let tight = textureSampleLevel(nearGlow, linearSampler, uv, 0.0).rgb;
    let wide = textureSampleLevel(farGlow, linearSampler, uv, 0.0).rgb;
    return (tight * 0.45 + wide * 0.55) * post.bloomIntensity;
  }
  return vec3f(0.0);
}

fn gradeColor(rgb: vec3f) -> vec3f {
  let balance = vec3f(post.grade.x + post.grade.y * 0.3, -post.grade.y, -post.grade.x + post.grade.y * 0.3);
  let balanced = rgb * exp2(balance);
  let gray = dot(balanced, vec3f(0.2126, 0.7152, 0.0722));
  let contrast = (mix(vec3f(gray), balanced, post.grade.z) - 0.18) * post.grade.w + 0.18;
  let graded = pow(max(contrast + post.lift.rgb, vec3f(0.0)), 1.0 / max(post.gamma.rgb, vec3f(0.01))) * post.gain.rgb;
  if (post.lift.w <= 0.0) { return graded; }
  let size = vec3f(textureDimensions(colorLut));
  let uvw = (clamp(graded, vec3f(0.0), vec3f(1.0)) * (size - 1.0) + 0.5) / size;
  return mix(graded, textureSampleLevel(colorLut, lutSampler, uvw, 0.0).rgb, post.lift.w);
}

// use resolved alpha even when the covered samples are brighter than white.
// only purely additive light over a transparent clear has no coverage to unpremultiply.
fn coverage(rgb: vec3f, alpha: f32) -> f32 {
  return select(clamp(max(rgb.r, max(rgb.g, rgb.b)), 0.0, 1.0), alpha, alpha > 0.0);
}

// the scene holds premultiplied color, so a camera cleared to transparent
// shows the page behind the canvas
fn displayColor(rgb: vec3f, uv: vec2f, alpha: f32) -> vec3f {
  let source = rgb / max(alpha, 1e-4);
  let mapped = tonemap(source * post.exposure + bloomAt(uv), post.tonemapCurve);
  return pow(max(gradeColor(mapped), vec3f(0.0)), vec3f(1.0 / 2.2));
}

fn finishDisplay(rgb: vec3f, uv: vec2f, pixel: vec2f) -> vec3f {
  if (!inRegion(uv)) { return rgb; }
  let local = (uv - post.region.xy) / post.region.zw;
  let radius = length((local - 0.5) * 2.0);
  let smoothness = max(0.005, post.grain.x);
  let vignette = smoothstep(1.0 - smoothness, 1.0, radius) * post.vignette.w;
  let color = mix(rgb, pow(max(post.vignette.rgb, vec3f(0.0)), vec3f(1.0 / 2.2)), clamp(vignette, 0.0, 1.0));
  let cell = floor(pixel / max(0.5, post.grain.z));
  let random = fract(sin(dot(cell, vec2f(12.9898, 78.233)) + floor(post.grain.w * 60.0)) * 43758.5453) - 0.5;
  return color + random * post.grain.y;
}

@fragment fn composite(in: Screen) -> @location(0) vec4f {
  let sample = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  let alpha = clamp(sample.a, 0.0, 1.0);
  let strength = coverage(sample.rgb, alpha);
  if (strength <= 0.0) { return vec4f(0.0); }
  return vec4f(finishDisplay(displayColor(sample.rgb, in.uv, strength), in.uv, in.position.xy) * strength, alpha);
}
`,b=new WeakMap;function M(n){let t=b.get(n);if(t)return t;let e=n.createShaderModule({label:"scene post",code:y(G)}),i=n.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}},{binding:4,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}]}),r=n.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}},{binding:2,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:3,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:4,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}]}),o=n.createPipelineLayout({bindGroupLayouts:[i]}),a=n.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{viewDimension:"3d"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}}]}),s=n.createPipelineLayout({bindGroupLayouts:[r,a]}),l=n.createSampler({magFilter:"linear",minFilter:"linear"}),c=n.createTexture({dimension:"3d",size:[1,1,1],format:"rgba8unorm",usage:GPUTextureUsage.TEXTURE_BINDING}),f=n.createBindGroup({layout:a,entries:[{binding:0,resource:c.createView()},{binding:1,resource:l}]}),m=F(n,!0),g=u=>n.createRenderPipelineAsync({label:`post:${u}`,layout:o,vertex:{module:e,entryPoint:"fullscreen"},fragment:{module:e,entryPoint:u,targets:[{format:m}]}}),p={module:e,filterLayout:i,compositeLayout:r,lutLayout:a,filterPipelineLayout:o,compositePipelineLayout:s,sampler:l,emptyLut:c,neutralLut:f,bloomFormat:m,extract:g("extract"),spread:g("spread"),composites:new Map,customModules:new Map,customPipelines:new Map};return b.set(n,p),p}var h=class n{constructor(t,e,i,r,o,a){this.device=t;this.extract=i;this.spread=r;this.composite=o;this.cache=e,this.filterLayout=e.filterLayout,this.compositeLayout=e.compositeLayout,this.lutLayout=e.lutLayout,this.sampler=e.sampler,this.neutralLut=e.neutralLut,this.sceneFormat=a,this.bloomFormat=e.bloomFormat,this.uniformBuffer=t.createBuffer({size:144,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})}uniformBuffer;cache;filterLayout;compositeLayout;lutLayout;sampler;neutralLut;sceneFormat;bloomFormat;static async create(t,e,i=P){let r=M(t),o=r.composites.get(e);o||(o=t.createRenderPipelineAsync({label:"post:composite",layout:r.compositePipelineLayout,vertex:{module:r.module,entryPoint:"fullscreen"},fragment:{module:r.module,entryPoint:"composite",targets:[{format:e}]}}).catch(c=>{throw r.composites.delete(e),c}),r.composites.set(e,o));let[a,s,l]=await Promise.all([r.extract,r.spread,o]);return new n(t,r,a,s,l,i)}get uniform(){return this.uniformBuffer}lutGroup(t,e){return this.device.createBindGroup({layout:this.lutLayout,entries:[{binding:0,resource:t},{binding:1,resource:e}]})}pipelineDescriptor(t,e,i,r=!1){let o=this.cache.customModules.get(i);return o||(o=this.device.createShaderModule({code:y(G+i)}),this.cache.customModules.set(i,o)),{layout:r?this.cache.filterPipelineLayout:this.cache.compositePipelineLayout,vertex:{module:o,entryPoint:"fullscreen"},fragment:{module:o,entryPoint:e,targets:[{format:t}]}}}createPipeline(t,e,i,r=!1){return this.device.createRenderPipeline(this.pipelineDescriptor(t,e,i,r))}createPipelineAsync(t,e,i,r=!1){let o=`${t}\0${e}\0${r?1:0}\0${i}`,a=this.cache.customPipelines.get(o);return a||(a=this.device.createRenderPipelineAsync(this.pipelineDescriptor(t,e,i,r)).catch(s=>{throw this.cache.customPipelines.delete(o),s}),this.cache.customPipelines.set(o,a)),a}filterGroup(t){return this.device.createBindGroup({layout:this.filterLayout,entries:[{binding:0,resource:t},{binding:1,resource:this.sampler},{binding:4,resource:{buffer:this.uniformBuffer}}]})}createTargets(t,e,i,r=this.composite){let o=(v,L,S,R=0)=>this.device.createTexture({label:L,size:[Math.max(1,Math.ceil(t*v)),Math.max(1,Math.ceil(e*v))],format:S,usage:GPUTextureUsage.RENDER_ATTACHMENT|GPUTextureUsage.TEXTURE_BINDING|R}),a=o(1,"scene hdr",this.sceneFormat,GPUTextureUsage.COPY_SRC),s=o(.25,"bloom near",this.bloomFormat),l=o(.125,"bloom far",this.bloomFormat),c=a.createView(),f=s.createView(),m=l.createView(),g=typeof GPUTextureUsage<"u"?Reflect.get(GPUTextureUsage,"TRANSIENT_ATTACHMENT"):0,p=typeof g=="number"?g:0,u=i>1?this.device.createTexture({size:[t,e],sampleCount:i,format:this.sceneFormat,usage:GPUTextureUsage.RENDER_ATTACHMENT|p}):void 0,d=this.device.createTexture({size:[t,e],sampleCount:i,format:"depth32float",usage:GPUTextureUsage.RENDER_ATTACHMENT|GPUTextureUsage.TEXTURE_BINDING}),x=this.sceneFormat==="rg11b10ufloat"?4:8,U=this.bloomFormat==="rg11b10ufloat"?4:8,T=x*a.width*a.height+U*(s.width*s.height+l.width*l.height)+4*t*e*i+(u&&!p?x*t*e*i:0),w=[{pipeline:this.extract,bindings:this.filterGroup(c),target:f},{pipeline:this.spread,bindings:this.filterGroup(f),target:m},{pipeline:r,bindings:this.device.createBindGroup({layout:this.compositeLayout,entries:[{binding:0,resource:c},{binding:1,resource:this.sampler},{binding:2,resource:f},{binding:3,resource:m},{binding:4,resource:{buffer:this.uniformBuffer}}]})}];return{native:{color:u?.createView()??c,depth:d.createView(),scene:u?c:void 0,hdr:a,transientColor:!!(u&&p),bloom:w},bytes:T,dispose(){for(let v of[a,s,l,u,d])v?.destroy()}}}dispose(){this.uniformBuffer.destroy()}};export{h as PostStack,P as hdrFormat,F as resolveHdrFormat};
