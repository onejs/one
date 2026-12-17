import x from"typegpu";import{recordOf as U}from"../assets.js";import{EffectInput as F}from"./effectInput.js";import{effectStore as h}from"./effects.js";import{textureShader as w}from"./materialTextures.js";import{unrollLoops as L}from"./unrollLoops.js";var g=`
@fragment fn gradeDisplay(in: Screen) -> @location(0) vec4f {
  let sample = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  let alpha = clamp(sample.a, 0.0, 1.0);
  let strength = coverage(sample.rgb, alpha);
  if (strength <= 0.0) { return vec4f(0.0); }
  return vec4f(displayColor(sample.rgb, in.uv, strength) * strength, alpha);
}

@fragment fn presentDisplay(in: Screen) -> @location(0) vec4f {
  let color = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  return vec4f(finishDisplay(color.rgb, in.uv, in.position.xy), color.a);
}
`,G=m=>`
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_${m?"multisampled_":""}2d;
struct EffectFrame {
  params: vec4f, region: vec4f, timeWeight: vec4f,
  eye: vec4f, right: vec4f, up: vec4f, forward: vec4f,
}
@group(0) @binding(2) var<uniform> frame: EffectFrame;

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
`,S=class m{constructor(e,t,i,n){this.device=e;this.msaa=t;this.sceneFormat=i;this.postPipelines=n}compiled=new Map;pending=new Map;postPipelines;static async create(e,t,i,n){let o=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"depth",multisampled:n}},{binding:2,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:112}}]}),s=t.sceneFormat,[r,p,d]=await Promise.all([t.createPipelineAsync(i,"presentDisplay",g,!0),t.createPipelineAsync(s,"gradeDisplay",g),i==="rgba8unorm"?void 0:t.createPipelineAsync("rgba8unorm","presentDisplay",g,!0)]);return new m(e,n,s,{input:o,grade:p,canvas:r,ldr:d??r})}prepare(e){return Promise.all(Array.from(e,t=>{let i=h.resolve(t);if(!(!i||this.compiled.has(i.id)))return this.compileAsync(i.id,i.value)}))}needsTextures(e){for(let t of e)if(h.resolve(t)?.value.textures?.length)return!0;return!1}assets(e,t,i,n){let o=[];for(let s of e){let r=h.resolve(s);if(!r)continue;let p=this.compiled.get(r.id);if(!p){this.pending.has(r.id)||n(this.compileAsync(r.id,r.value),s);continue}let{pipeline:d,layout:y,maps:u}=p;u.length&&!t||o.push({id:s,pipeline:d,layout:y,display:r.value.stage==="display",depth:!!r.value.reads?.sceneDepth,maps:t?u.map(c=>{let l=U(c.id)?.kind==="renderTarget"?c.id:0;return l&&i(l),{...t.get(c,!!l),target:l}}):[]})}return o}evict(e){this.compiled.delete(e),this.pending.delete(e)}async loadDepthOfField(){let{depthOfFieldWGSL:e}=await import("./depthOfFieldGpu.js");this.postPipelines.depthOfField=await this.postPipeline("depthOfField",e)}postPipeline(e,t,i){let n=this.device.createShaderModule({code:G(this.msaa)+t});return this.device.createRenderPipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:i?[this.postPipelines.input,i]:[this.postPipelines.input]}),vertex:{module:n,entryPoint:"fullscreen"},fragment:{module:n,entryPoint:e,targets:[{format:this.sceneFormat}]}})}compileAsync(e,t){let i=this.pending.get(e);if(i)return i;let{fragment:n,uniforms:o,textures:s,reads:r}=t,p=(s??[]).map(({slot:a,texture:v})=>({id:v,kind:a.kind,srgb:!1,slot:a})),{config:d,declarations:y}=w(p,0),u=o&&x.const(o.schema,o.schema(o.value)),c=[];for(let[a,{kind:v}]of p.entries())c.push({binding:a*2,visibility:GPUShaderStage.FRAGMENT,texture:{viewDimension:v}},{binding:a*2+1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}});let l=c.length?this.device.createBindGroupLayout({entries:c}):void 0,P=this.device.createShaderModule({code:L(x.resolve({config:d,externals:{EffectInput:F,userEffect:n,...u&&{effectValues:u}},template:`
${G(this.msaa)}
${y}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let color = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return color; }
  let z = ${r?.sceneDepth?"textureLoad(depth, vec2i(pos.xy), 0)":"1.0"};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, 1.0 / frame.region.zw, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${u?", effectValues":""});
  return mix(color, result, frame.timeWeight.y);
}
`}))}),b=[this.postPipelines.input];l&&b.push(l);let f=this.device.createRenderPipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:b}),vertex:{module:P,entryPoint:"fullscreen"},fragment:{module:P,entryPoint:"run",targets:[{format:this.sceneFormat}]}}).then(a=>{this.pending.get(e)===f&&(this.pending.delete(e),this.compiled.set(e,{pipeline:a,layout:l,maps:p}))}).catch(a=>{throw this.pending.get(e)===f&&this.pending.delete(e),a});return this.pending.set(e,f),f}};export{S as EffectGpu};
