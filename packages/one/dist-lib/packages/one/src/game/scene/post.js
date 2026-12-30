import{unrollLoops as S}from"./unrollLoops.js";var G="rgba16float",A=64512;function B(i,e){return e&&i.features.has("rg11b10ufloat-renderable")?"rg11b10ufloat":G}var L=`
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

fn karisWeight(rgb: vec3f) -> f32 {
  let luma = dot(rgb, vec3f(0.2126, 0.7152, 0.0722));
  return 1.0 / (1.0 + luma);
}

// 13-tap Jimenez downsample with Karis 5-quad firefly suppression on first extract
@fragment fn extract(in: Screen) -> @location(0) vec4f {
  if (!inRegion(in.uv)) { return vec4f(0.0); }
  let texel = 1.0 / vec2f(textureDimensions(scene));
  let step = texel * max(0.5, post.bloomRadius);
  let lo = post.region.xy + texel * 0.5;
  let hi = max(lo, post.region.xy + post.region.zw - texel * 0.5);
  let a = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-2.0, -2.0) * step, lo, hi), 0.0).rgb);
  let b = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 0.0, -2.0) * step, lo, hi), 0.0).rgb);
  let c = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 2.0, -2.0) * step, lo, hi), 0.0).rgb);
  let d = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0, -1.0) * step, lo, hi), 0.0).rgb);
  let e = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0, -1.0) * step, lo, hi), 0.0).rgb);
  let f = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-2.0,  0.0) * step, lo, hi), 0.0).rgb);
  let g = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv, lo, hi), 0.0).rgb);
  let h = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 2.0,  0.0) * step, lo, hi), 0.0).rgb);
  let i = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0,  1.0) * step, lo, hi), 0.0).rgb);
  let j = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0,  1.0) * step, lo, hi), 0.0).rgb);
  let k = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-2.0,  2.0) * step, lo, hi), 0.0).rgb);
  let l = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 0.0,  2.0) * step, lo, hi), 0.0).rgb);
  let m = bright(textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 2.0,  2.0) * step, lo, hi), 0.0).rgb);

  let q0 = (d + e + i + j) * 0.25;
  let q1 = (a + b + f + g) * 0.25;
  let q2 = (b + c + g + h) * 0.25;
  let q3 = (f + g + k + l) * 0.25;
  let q4 = (g + h + l + m) * 0.25;
  let w0 = 0.5 * karisWeight(q0);
  let w1 = 0.125 * karisWeight(q1);
  let w2 = 0.125 * karisWeight(q2);
  let w3 = 0.125 * karisWeight(q3);
  let w4 = 0.125 * karisWeight(q4);
  let glow = (q0 * w0 + q1 * w1 + q2 * w2 + q3 * w3 + q4 * w4) / max(w0 + w1 + w2 + w3 + w4, 1e-5);
  return vec4f(glow, 1.0);
}

// 13-tap Jimenez progressive downsample
@fragment fn spread(in: Screen) -> @location(0) vec4f {
  let texel = 1.0 / vec2f(textureDimensions(scene));
  let step = texel * max(0.5, post.bloomRadius);
  let lo = post.region.xy + texel * 0.5;
  let hi = max(lo, post.region.xy + post.region.zw - texel * 0.5);
  let a = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-2.0, -2.0) * step, lo, hi), 0.0).rgb;
  let b = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 0.0, -2.0) * step, lo, hi), 0.0).rgb;
  let c = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 2.0, -2.0) * step, lo, hi), 0.0).rgb;
  let d = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0, -1.0) * step, lo, hi), 0.0).rgb;
  let e = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0, -1.0) * step, lo, hi), 0.0).rgb;
  let f = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-2.0,  0.0) * step, lo, hi), 0.0).rgb;
  let g = textureSampleLevel(scene, linearSampler, clamp(in.uv, lo, hi), 0.0).rgb;
  let h = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 2.0,  0.0) * step, lo, hi), 0.0).rgb;
  let i = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0,  1.0) * step, lo, hi), 0.0).rgb;
  let j = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0,  1.0) * step, lo, hi), 0.0).rgb;
  let k = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-2.0,  2.0) * step, lo, hi), 0.0).rgb;
  let l = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 0.0,  2.0) * step, lo, hi), 0.0).rgb;
  let m = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 2.0,  2.0) * step, lo, hi), 0.0).rgb;
  let glow = (d + e + i + j) * 0.125 + (a + c + k + m) * 0.03125 + (b + f + h + l) * 0.0625 + g * 0.125;
  return vec4f(glow, 1.0);
}

// 9-tap Jimenez tent upsample, additively blended onto the next finer mip level
@fragment fn upsample(in: Screen) -> @location(0) vec4f {
  let texel = 1.0 / vec2f(textureDimensions(scene));
  let step = texel * (1.15 * max(0.5, post.bloomRadius));
  let lo = post.region.xy + texel * 0.5;
  let hi = max(lo, post.region.xy + post.region.zw - texel * 0.5);
  let a = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0, -1.0) * step, lo, hi), 0.0).rgb;
  let b = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 0.0, -1.0) * step, lo, hi), 0.0).rgb;
  let c = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0, -1.0) * step, lo, hi), 0.0).rgb;
  let d = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0,  0.0) * step, lo, hi), 0.0).rgb;
  let e = textureSampleLevel(scene, linearSampler, clamp(in.uv, lo, hi), 0.0).rgb;
  let f = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0,  0.0) * step, lo, hi), 0.0).rgb;
  let g = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f(-1.0,  1.0) * step, lo, hi), 0.0).rgb;
  let h = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 0.0,  1.0) * step, lo, hi), 0.0).rgb;
  let i = textureSampleLevel(scene, linearSampler, clamp(in.uv + vec2f( 1.0,  1.0) * step, lo, hi), 0.0).rgb;
  let tent = (a + c + g + i) * 0.0625 + (b + d + f + h) * 0.125 + e * 0.25;
  return vec4f(tent * 0.85, 1.0);
}

fn tonemapAces(x: vec3f) -> vec3f {
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), vec3f(0.0), vec3f(1.0));
}

fn agxDefaultContrastApprox(x: vec3f) -> vec3f {
  let x2 = x * x;
  let x4 = x2 * x2;
  return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}

fn agxDisplay(val: vec3f) -> vec3f {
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
  v = clamp(log2(max(v, vec3f(1e-10))), vec3f(-12.47393), vec3f(4.026069));
  v = v * (1.0 / 16.499999) + (12.47393 / 16.499999);
  v = agxDefaultContrastApprox(v);
  return clamp(agxMatInv * v, vec3f(0.0), vec3f(1.0));
}

fn tonemapAgx(val: vec3f) -> vec3f {
  // the sigmoid's output is display-encoded; grading and the output encode take linear
  return pow(agxDisplay(val), vec3f(2.2));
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
    // 5-mip pyramid with 0.85 upsample decay sums to (1 - 0.85^5) / (1 - 0.85) = 3.7086
    let pyramid = textureSampleLevel(nearGlow, linearSampler, uv, 0.0).rgb;
    return pyramid * (post.bloomIntensity * 0.26964);
  }
  return vec3f(0.0);
}

fn gradeLinear(rgb: vec3f) -> vec3f {
  var balanced = rgb;
  if (post.grade.x != 0.0 || post.grade.y != 0.0) {
    let balance = vec3f(post.grade.x + post.grade.y * 0.3, -post.grade.y, -post.grade.x + post.grade.y * 0.3);
    balanced *= exp2(balance);
  }
  var contrast = balanced;
  if (post.grade.z != 1.0) {
    let gray = dot(balanced, vec3f(0.2126, 0.7152, 0.0722));
    contrast = mix(vec3f(gray), balanced, post.grade.z);
  }
  if (post.grade.w != 1.0) {
    contrast = (contrast - 0.18) * post.grade.w + 0.18;
  }
  return max(contrast + post.lift.rgb, vec3f(0.0));
}

fn gradeColor(rgb: vec3f) -> vec3f {
  var lifted = gradeLinear(rgb);
  if (any(post.gamma.rgb != vec3f(1.0))) {
    lifted = pow(lifted, 1.0 / max(post.gamma.rgb, vec3f(0.01)));
  }
  let graded = lifted * post.gain.rgb;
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
  let hdr = source * post.exposure + bloomAt(uv);
  // agx is already display-encoded, so pure linear gain cancels both 2.2 powers.
  if (
    post.tonemapCurve == 1u &&
    post.grade.x == 0.0 &&
    post.grade.y == 0.0 &&
    post.grade.z == 1.0 &&
    post.grade.w == 1.0 &&
    all(post.lift == vec4f(0.0)) &&
    all(post.gamma.rgb == vec3f(1.0))
  ) {
    return agxDisplay(hdr) * pow(max(post.gain.rgb, vec3f(0.0)), vec3f(1.0 / 2.2));
  }
  let mapped = tonemap(hdr, post.tonemapCurve);
  // without a 3d lut, gamma and display encoding fold into a single pow.
  if (post.lift.w <= 0.0) {
    let lifted = gradeLinear(mapped);
    let encoded = pow(lifted, 1.0 / (max(post.gamma.rgb, vec3f(0.01)) * 2.2));
    if (all(post.gain.rgb == vec3f(1.0))) { return encoded; }
    return encoded * pow(max(post.gain.rgb, vec3f(0.0)), vec3f(1.0 / 2.2));
  }
  return pow(max(gradeColor(mapped), vec3f(0.0)), vec3f(1.0 / 2.2));
}

fn finishDisplay(rgb: vec3f, uv: vec2f, pixel: vec2f) -> vec3f {
  if ((post.vignette.w <= 0.0 && post.grain.y <= 0.0) || !inRegion(uv)) { return rgb; }
  var color = rgb;
  if (post.vignette.w > 0.0) {
    let local = (uv - post.region.xy) / post.region.zw;
    let radius = length((local - 0.5) * 2.0);
    let smoothness = max(0.005, post.grain.x);
    let vignette = smoothstep(1.0 - smoothness, 1.0, radius) * post.vignette.w;
    color = mix(color, pow(max(post.vignette.rgb, vec3f(0.0)), vec3f(1.0 / 2.2)), clamp(vignette, 0.0, 1.0));
  }
  if (post.grain.y > 0.0) {
    let cell = floor(pixel / max(0.5, post.grain.z));
    let random = fract(sin(dot(cell, vec2f(12.9898, 78.233)) + floor(post.grain.w * 60.0)) * 43758.5453) - 0.5;
    color += random * post.grain.y;
  }
  return color;
}

@fragment fn composite(in: Screen) -> @location(0) vec4f {
  let sample = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  let alpha = clamp(sample.a, 0.0, 1.0);
  let strength = coverage(sample.rgb, alpha);
  if (strength <= 0.0) { return vec4f(0.0); }
  return vec4f(finishDisplay(displayColor(sample.rgb, in.uv, strength), in.uv, in.position.xy) * strength, alpha);
}
`,h=new WeakMap;function U(i){let e=h.get(i);if(e)return e;let t=i.createShaderModule({label:"scene post",code:S(L)}),a=i.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}},{binding:4,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}]}),r=i.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}},{binding:2,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:3,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:4,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform"}}]}),l=i.createPipelineLayout({bindGroupLayouts:[a]}),o=i.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{viewDimension:"3d"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}}]}),s=i.createPipelineLayout({bindGroupLayouts:[r,o]}),p=i.createSampler({magFilter:"linear",minFilter:"linear"}),c=i.createTexture({dimension:"3d",size:[1,1,1],format:"rgba8unorm",usage:GPUTextureUsage.TEXTURE_BINDING}),d=i.createBindGroup({layout:o,entries:[{binding:0,resource:c.createView()},{binding:1,resource:p}]}),g=B(i,!0),f=(v,x=!1)=>i.createRenderPipelineAsync({label:`post:${v}`,layout:l,vertex:{module:t,entryPoint:"fullscreen"},fragment:{module:t,entryPoint:v,targets:[{format:g,blend:x?{color:{srcFactor:"one",dstFactor:"one"},alpha:{srcFactor:"zero",dstFactor:"one"}}:void 0}]}}),u={module:t,filterLayout:a,compositeLayout:r,lutLayout:o,filterPipelineLayout:l,compositePipelineLayout:s,sampler:p,emptyLut:c,neutralLut:d,bloomFormat:g,extract:f("extract"),spread:f("spread"),upsample:f("upsample",!0),customModules:new Map,pipelines:new b};return h.set(i,u),u}var b=class{groups=new WeakMap;load(e,t,a=this){let r=this.groups.get(a);r||(r=new Map,this.groups.set(a,r));let l=r.get(e);return l||(l=t().catch(o=>{throw r.delete(e),o}),r.set(e,l)),l}};function y(i,e,t,a){return U(i).pipelines.load(e,()=>i.createRenderPipelineAsync(t()),a)}var P=class i{constructor(e,t,a,r,l,o,s){this.device=e;this.extract=a;this.spread=r;this.upsample=l;this.composite=o;this.cache=t,this.filterLayout=t.filterLayout,this.compositeLayout=t.compositeLayout,this.lutLayout=t.lutLayout,this.sampler=t.sampler,this.neutralLut=t.neutralLut,this.sceneFormat=s,this.bloomFormat=t.bloomFormat,this.uniformBuffer=e.createBuffer({size:144,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST})}uniformBuffer;cache;filterLayout;compositeLayout;lutLayout;sampler;neutralLut;sceneFormat;bloomFormat;static async create(e,t,a=G){let r=U(e),[l,o,s,p]=await Promise.all([r.extract,r.spread,r.upsample,y(e,`composite/${t}`,()=>({label:"post:composite",layout:r.compositePipelineLayout,vertex:{module:r.module,entryPoint:"fullscreen"},fragment:{module:r.module,entryPoint:"composite",targets:[{format:t}]}}))]);return new i(e,r,l,o,s,p,a)}get uniform(){return this.uniformBuffer}lutGroup(e,t){return this.device.createBindGroup({layout:this.lutLayout,entries:[{binding:0,resource:e},{binding:1,resource:t}]})}pipelineDescriptor(e,t,a,r=!1){let l=this.cache.customModules.get(a);return l||(l=this.device.createShaderModule({code:S(L+a)}),this.cache.customModules.set(a,l)),{layout:r?this.cache.filterPipelineLayout:this.cache.compositePipelineLayout,vertex:{module:l,entryPoint:"fullscreen"},fragment:{module:l,entryPoint:t,targets:[{format:e}]}}}createPipeline(e,t,a,r=!1){return this.device.createRenderPipeline(this.pipelineDescriptor(e,t,a,r))}createPipelineAsync(e,t,a,r=!1){let l=`${e}\0${t}\0${r?1:0}\0${a}`;return y(this.device,l,()=>this.pipelineDescriptor(e,t,a,r))}filterGroup(e){return this.device.createBindGroup({layout:this.filterLayout,entries:[{binding:0,resource:e},{binding:1,resource:this.sampler},{binding:4,resource:{buffer:this.uniformBuffer}}]})}createTargets(e,t,a,r=this.composite){let l=(n,m,D,M=0)=>this.device.createTexture({label:m,size:[Math.max(1,Math.ceil(e*n)),Math.max(1,Math.ceil(t*n))],format:D,usage:GPUTextureUsage.RENDER_ATTACHMENT|GPUTextureUsage.TEXTURE_BINDING|M}),o=l(1,"scene hdr",this.sceneFormat,GPUTextureUsage.COPY_SRC),s=[.5,.25,.125,.0625,.03125].map((n,m)=>l(n,`bloom mip ${m}`,this.bloomFormat)),p=o.createView(),c=s.map(n=>n.createView()),d=c.map(n=>this.filterGroup(n)),g=typeof GPUTextureUsage<"u"?Reflect.get(GPUTextureUsage,"TRANSIENT_ATTACHMENT"):0,f=typeof g=="number"?g:0,u=a>1?this.device.createTexture({size:[e,t],sampleCount:a,format:this.sceneFormat,usage:GPUTextureUsage.RENDER_ATTACHMENT|f}):void 0,v=this.device.createTexture({size:[e,t],sampleCount:a,format:"depth32float",usage:GPUTextureUsage.RENDER_ATTACHMENT|GPUTextureUsage.TEXTURE_BINDING}),x=this.sceneFormat==="rg11b10ufloat"?4:8,w=this.bloomFormat==="rg11b10ufloat"?4:8,T=s.reduce((n,m)=>n+m.width*m.height,0),R=x*o.width*o.height+w*T+4*e*t*a+(u&&!f?x*e*t*a:0),F=[{pipeline:this.extract,bindings:this.filterGroup(p),target:c[0]},...c.slice(1).map((n,m)=>({pipeline:this.spread,bindings:d[m],target:n})),...[3,2,1,0].map(n=>({pipeline:this.upsample,bindings:d[n+1],target:c[n],load:!0})),{pipeline:r,bindings:this.device.createBindGroup({layout:this.compositeLayout,entries:[{binding:0,resource:p},{binding:1,resource:this.sampler},{binding:2,resource:c[0]},{binding:3,resource:c[1]},{binding:4,resource:{buffer:this.uniformBuffer}}]})}];return{native:{color:u?.createView()??p,depth:v.createView(),scene:u?p:void 0,hdr:o,transientColor:!!(u&&f),bloom:F},bytes:R,dispose(){for(let n of[o,...s,u,v])n?.destroy()}}}dispose(){this.uniformBuffer.destroy()}};export{b as PostPipelines,P as PostStack,y as cachedPostPipeline,G as hdrFormat,A as maxHdr,B as resolveHdrFormat};
