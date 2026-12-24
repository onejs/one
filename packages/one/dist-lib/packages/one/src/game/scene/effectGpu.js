import x from"typegpu";import{EffectInput as w}from"./effectInput.js";import{effectStore as y}from"./effects.js";import{bufferMaps as L,mapLayoutEntries as D,readOnly as M,textureShader as E}from"./materialTextures.js";import{cachedPostPipeline as T}from"./post.js";import{unrollLoops as A}from"./unrollLoops.js";var g=`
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
`,G=d=>`
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_${d?"multisampled_":""}2d;
struct EffectFrame {
  params: vec4f, region: vec4f, timeWeight: vec4f,
  eye: vec4f, right: vec4f, up: vec4f, forward: vec4f,
}
@group(0) @binding(2) var<uniform> frame: EffectFrame;

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
`,S=class d{constructor(e,t,i,o){this.device=e;this.msaa=t;this.sceneFormat=i;this.postPipelines=o}compiled=new Map;pending=new Map;postPipelines;static async create(e,t,i,o){let r=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"depth",multisampled:o}},{binding:2,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:112}}]}),a=t.sceneFormat,[n,p,s]=await Promise.all([t.createPipelineAsync(i,"presentDisplay",g,!0),t.createPipelineAsync(a,"gradeDisplay",g),i==="rgba8unorm"?void 0:t.createPipelineAsync("rgba8unorm","presentDisplay",g,!0)]);return new d(e,o,a,{input:r,grade:p,canvas:n,ldr:s??n})}prepare(e){return Promise.all(Array.from(e,t=>{let i=y.resolve(t);if(!(!i||this.compiled.has(i.id)))return this.compileAsync(i.id,i.value)}))}needsTextures(e){for(let t of e){let i=y.resolve(t)?.value;if(i?.textures?.length||i?.buffers?.length)return!0}return!1}assets(e,t,i,o){let r=[];for(let a of e){let n=y.resolve(a);if(!n)continue;let p=this.compiled.get(n.id);if(!p){this.pending.has(n.id)||o(this.compileAsync(n.id,n.value),a);continue}let{pipeline:s,layout:m,maps:u}=p;if(u.length&&!t)continue;let c=t&&u.map(h=>t.bind(h,i));c?.includes(void 0)||r.push({id:a,pipeline:s,layout:m,display:n.value.stage==="display",depth:!!n.value.reads?.sceneDepth,maps:c??[]})}return r}evict(e){this.compiled.delete(e),this.pending.delete(e)}async loadDepthOfField(){let{depthOfFieldWGSL:e}=await import("./depthOfFieldGpu.js");this.postPipelines.depthOfField=await this.postPipeline("depthOfField",e)}postPipeline(e,t,i){return this.pipeline(e,G(this.msaa)+t,i,this.device)}pipeline(e,t,i,o){let r=`${this.sceneFormat}/${e}/${t}`;return T(this.device,r,()=>{let a=this.device.createShaderModule({code:t});return{layout:this.device.createPipelineLayout({bindGroupLayouts:i?[this.postPipelines.input,i]:[this.postPipelines.input]}),vertex:{module:a,entryPoint:"fullscreen"},fragment:{module:a,entryPoint:e,targets:[{format:this.sceneFormat}]}}},o)}compileAsync(e,t){let i=this.pending.get(e);if(i)return i;let{fragment:o,uniforms:r,textures:a,buffers:n,reads:p}=t,s=[...(a??[]).map(({slot:l,texture:F})=>({id:F,kind:l.kind,srgb:!1,slot:l})),...L(n,"Scene.effect")];M(s,"Scene.effect");let{config:m,declarations:u,externals:c,bindings:h}=E(s,0),v=r&&x.const(r.schema,r.schema(r.value)),P=D(s,h,()=>GPUShaderStage.FRAGMENT),b=P.length?this.device.createBindGroupLayout({entries:P}):void 0,U=A(x.resolve({config:m,externals:{...c,EffectInput:w,userEffect:o,...v&&{effectValues:v}},template:`
${G(this.msaa)}
${u}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let color = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return color; }
  let z = ${p?.sceneDepth?"textureLoad(depth, vec2i(pos.xy), 0)":"1.0"};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, 1.0 / frame.region.zw, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${v?", effectValues":""});
  return mix(color, result, frame.timeWeight.y);
}
`})),f=this.pipeline("run",U,b,t).then(l=>{this.pending.get(e)===f&&(this.pending.delete(e),this.compiled.set(e,{pipeline:l,layout:b,maps:s}))}).catch(l=>{throw this.pending.get(e)===f&&this.pending.delete(e),l});return this.pending.set(e,f),f}};export{S as EffectGpu};
