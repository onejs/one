import G from"typegpu";import{recordOf as w}from"../assets.js";import{EffectInput as A}from"./effectInput.js";import{effectStore as h}from"./effects.js";import{textureShader as D}from"./materialTextures.js";import{hdrFormat as g}from"./post.js";var P=`
@fragment fn gradeDisplay(in: Screen) -> @location(0) vec4f {
  let sample = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  let alpha = clamp(sample.a, 0.0, 1.0);
  let strength = coverage(sample.rgb, alpha);
  return vec4f(displayColor(in.uv, strength) * strength, alpha);
}

@fragment fn presentDisplay(in: Screen) -> @location(0) vec4f {
  let color = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  return vec4f(finishDisplay(color.rgb, in.uv, in.position.xy), color.a);
}
`,S=f=>`
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_${f?"multisampled_":""}2d;
struct EffectFrame {
  params: vec4f, region: vec4f, timeWeight: vec4f,
  eye: vec4f, right: vec4f, up: vec4f, forward: vec4f,
}
@group(0) @binding(2) var<uniform> frame: EffectFrame;

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
`,U=class f{constructor(e,i,t){this.device=e;this.msaa=i;this.postPipelines=t}compiled=new Map;pending=new Map;postPipelines;static async create(e,i,t,n){let a=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"depth",multisampled:n}},{binding:2,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:112}}]}),[s,r,p]=await Promise.all([i.createPipelineAsync(t,"presentDisplay",P,!0),i.createPipelineAsync(g,"gradeDisplay",P),t==="rgba8unorm"?void 0:i.createPipelineAsync("rgba8unorm","presentDisplay",P,!0)]);return new f(e,n,{input:a,grade:r,canvas:s,ldr:p??s})}prepare(e){return Promise.all(Array.from(e,i=>{let t=h.resolve(i);if(!(!t||this.compiled.has(t.id)))return this.compileAsync(t.id,t.value)}))}needsTextures(e){for(let i of e)if(h.resolve(i)?.value.textures?.length)return!0;return!1}assets(e,i,t,n){let a=[];for(let s of e){let r=h.resolve(s);if(!r)continue;let p=this.compiled.get(r.id);if(!p){this.pending.has(r.id)||n(this.compileAsync(r.id,r.value),s);continue}let{pipeline:m,layout:y,maps:c}=p;c.length&&!i||a.push({id:s,pipeline:m,layout:y,display:r.value.stage==="display",depth:!!r.value.reads?.sceneDepth,maps:i?c.map(u=>{let l=w(u.id)?.kind==="renderTarget"?u.id:0;return l&&t(l),{...i.get(u,!!l),target:l}}):[]})}return a}evict(e){this.compiled.delete(e),this.pending.delete(e)}async loadDepthOfField(){let{depthOfFieldWGSL:e}=await import("./depthOfFieldGpu.js");this.postPipelines.depthOfField=await this.postPipeline("depthOfField",e)}postPipeline(e,i,t){let n=this.device.createShaderModule({code:S(this.msaa)+i});return this.device.createRenderPipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:t?[this.postPipelines.input,t]:[this.postPipelines.input]}),vertex:{module:n,entryPoint:"fullscreen"},fragment:{module:n,entryPoint:e,targets:[{format:g}]}})}compileAsync(e,i){let t=this.pending.get(e);if(t)return t;let{fragment:n,uniforms:a,textures:s,reads:r}=i,p=(s??[]).map(({slot:o,texture:v})=>({id:v,kind:o.kind,srgb:!1,slot:o})),{config:m,declarations:y}=D(p,0),c=a&&G.const(a.schema,a.schema(a.value)),u=[];for(let[o,{kind:v}]of p.entries())u.push({binding:o*2,visibility:GPUShaderStage.FRAGMENT,texture:{viewDimension:v}},{binding:o*2+1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}});let l=u.length?this.device.createBindGroupLayout({entries:u}):void 0,b=this.device.createShaderModule({code:G.resolve({config:m,externals:{EffectInput:A,userEffect:n,...c&&{effectValues:c}},template:`
${S(this.msaa)}
${y}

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
`})}),x=[this.postPipelines.input];l&&x.push(l);let d=this.device.createRenderPipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:x}),vertex:{module:b,entryPoint:"fullscreen"},fragment:{module:b,entryPoint:"run",targets:[{format:g}]}}).then(o=>{this.pending.get(e)===d&&(this.pending.delete(e),this.compiled.set(e,{pipeline:o,layout:l,maps:p}))}).catch(o=>{throw this.pending.get(e)===d&&this.pending.delete(e),o});return this.pending.set(e,d),d}};export{U as EffectGpu};
