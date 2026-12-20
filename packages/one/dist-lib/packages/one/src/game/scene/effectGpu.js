import P from"typegpu";import{recordOf as S}from"../assets.js";import{EffectInput as U}from"./effectInput.js";import{effectStore as h}from"./effects.js";import{textureShader as F}from"./materialTextures.js";import{cachedPostPipeline as w}from"./post.js";import{unrollLoops as D}from"./unrollLoops.js";var y=`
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
`,b=m=>`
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
`,x=class m{constructor(e,t,i,o){this.device=e;this.msaa=t;this.sceneFormat=i;this.postPipelines=o}compiled=new Map;pending=new Map;postPipelines;static async create(e,t,i,o){let n=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"depth",multisampled:o}},{binding:2,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:112}}]}),a=t.sceneFormat,[r,p,f]=await Promise.all([t.createPipelineAsync(i,"presentDisplay",y,!0),t.createPipelineAsync(a,"gradeDisplay",y),i==="rgba8unorm"?void 0:t.createPipelineAsync("rgba8unorm","presentDisplay",y,!0)]);return new m(e,o,a,{input:n,grade:p,canvas:r,ldr:f??r})}prepare(e){return Promise.all(Array.from(e,t=>{let i=h.resolve(t);if(!(!i||this.compiled.has(i.id)))return this.compileAsync(i.id,i.value)}))}needsTextures(e){for(let t of e)if(h.resolve(t)?.value.textures?.length)return!0;return!1}assets(e,t,i,o){let n=[];for(let a of e){let r=h.resolve(a);if(!r)continue;let p=this.compiled.get(r.id);if(!p){this.pending.has(r.id)||o(this.compileAsync(r.id,r.value),a);continue}let{pipeline:f,layout:v,maps:c}=p;c.length&&!t||n.push({id:a,pipeline:f,layout:v,display:r.value.stage==="display",depth:!!r.value.reads?.sceneDepth,maps:t?c.map(l=>{let u=S(l.id)?.kind==="renderTarget"?l.id:0;return u&&i(u),{...t.get(l,!!u),target:u}}):[]})}return n}evict(e){this.compiled.delete(e),this.pending.delete(e)}async loadDepthOfField(){let{depthOfFieldWGSL:e}=await import("./depthOfFieldGpu.js");this.postPipelines.depthOfField=await this.postPipeline("depthOfField",e)}postPipeline(e,t,i){return this.pipeline(e,b(this.msaa)+t,i,this.device)}pipeline(e,t,i,o){let n=`${this.sceneFormat}/${e}/${t}`;return w(this.device,n,()=>{let a=this.device.createShaderModule({code:t});return{layout:this.device.createPipelineLayout({bindGroupLayouts:i?[this.postPipelines.input,i]:[this.postPipelines.input]}),vertex:{module:a,entryPoint:"fullscreen"},fragment:{module:a,entryPoint:e,targets:[{format:this.sceneFormat}]}}},o)}compileAsync(e,t){let i=this.pending.get(e);if(i)return i;let{fragment:o,uniforms:n,textures:a,reads:r}=t,p=(a??[]).map(({slot:s,texture:g})=>({id:g,kind:s.kind,srgb:!1,slot:s})),{config:f,declarations:v}=F(p,0),c=n&&P.const(n.schema,n.schema(n.value)),l=[];for(let[s,{kind:g}]of p.entries())l.push({binding:s*2,visibility:GPUShaderStage.FRAGMENT,texture:{viewDimension:g}},{binding:s*2+1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}});let u=l.length?this.device.createBindGroupLayout({entries:l}):void 0,G=D(P.resolve({config:f,externals:{EffectInput:U,userEffect:o,...c&&{effectValues:c}},template:`
${b(this.msaa)}
${v}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let color = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return color; }
  let z = ${r?.sceneDepth?"textureLoad(depth, vec2i(pos.xy), 0)":"1.0"};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, 1.0 / frame.region.zw, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${c?", effectValues":""});
  return mix(color, result, frame.timeWeight.y);
}
`})),d=this.pipeline("run",G,u,t).then(s=>{this.pending.get(e)===d&&(this.pending.delete(e),this.compiled.set(e,{pipeline:s,layout:u,maps:p}))}).catch(s=>{throw this.pending.get(e)===d&&this.pending.delete(e),s});return this.pending.set(e,d),d}};export{x as EffectGpu};
