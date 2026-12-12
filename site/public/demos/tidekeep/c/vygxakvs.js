import{ee,_t,lr,Pt,Tr,N}from"/demos/tidekeep/c/4c5xrdhd.js";import{$r}from"/demos/tidekeep/c/d8vz1xqs.js";import{T}from"/demos/tidekeep/c/client-926xep5b.js";var g=`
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
`,P=(f)=>`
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
`,F=class f{constructor(e,t,i){this.device=e,this.msaa=t,this.postPipelines=i}compiled=new Map;pending=new Map;postPipelines;static async create(e,t,i,n){let a=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"depth",multisampled:n}},{binding:2,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform",hasDynamicOffset:!0,minBindingSize:112}}]}),[l,r,p]=await Promise.all([t.createPipelineAsync(i,"presentDisplay",g,!0),t.createPipelineAsync(N,"gradeDisplay",g),i==="rgba8unorm"?void 0:t.createPipelineAsync("rgba8unorm","presentDisplay",g,!0)]);return new f(e,n,{input:a,grade:r,canvas:l,ldr:p??l})}prepare(e){return Promise.all(Array.from(e,(t)=>{let i=Tr.resolve(t);if(!(!i||this.compiled.has(i.id)))return this.compileAsync(i.id,i.value)}))}needsTextures(e){for(let t of e)if(Tr.resolve(t)?.value.textures?.length)return!0;return!1}assets(e,t,i,n){let a=[];for(let l of e){let r=Tr.resolve(l);if(!r)continue;let p=this.compiled.get(r.id);if(!p){this.pending.has(r.id)||n(this.compileAsync(r.id,r.value),l);continue}let{pipeline:m,layout:h,maps:u}=p;u.length&&!t||a.push({id:l,pipeline:m,layout:h,display:r.value.stage==="display",depth:!!r.value.reads?.sceneDepth,maps:t?u.map((c)=>{let o=ee(c.id)?.kind==="renderTarget"?c.id:0;return o&&i(o),{...t.get(c,!!o),target:o}}):[]})}return a}evict(e){this.compiled.delete(e),this.pending.delete(e)}async loadDepthOfField(){let{depthOfFieldWGSL:e}=await (T("q9xspw01"),import("/demos/tidekeep/c/q9xspw01.js"));this.postPipelines.depthOfField=await this.postPipeline("depthOfField",e)}postPipeline(e,t,i){let n=this.device.createShaderModule({code:P(this.msaa)+t});return this.device.createRenderPipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:i?[this.postPipelines.input,i]:[this.postPipelines.input]}),vertex:{module:n,entryPoint:"fullscreen"},fragment:{module:n,entryPoint:e,targets:[{format:N}]}})}compileAsync(e,t){let i=this.pending.get(e);if(i)return i;let{fragment:n,uniforms:a,textures:l,reads:r}=t,p=(l??[]).map(({slot:s,texture:v})=>({id:v,kind:s.kind,srgb:!1,slot:s})),{config:m,declarations:h}=$r(p,0),u=a&&_t(a.schema,a.schema(a.value)),c=[];for(let[s,{kind:v}]of p.entries())c.push({binding:s*2,visibility:GPUShaderStage.FRAGMENT,texture:{viewDimension:v}},{binding:s*2+1,visibility:GPUShaderStage.FRAGMENT,sampler:{type:"filtering"}});let o=c.length?this.device.createBindGroupLayout({entries:c}):void 0,y=this.device.createShaderModule({code:lr({config:m,externals:{EffectInput:Pt,userEffect:n,...u&&{effectValues:u}},template:`
${P(this.msaa)}
${h}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let color = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return color; }
  let z = ${r?.sceneDepth?"textureLoad(depth, vec2i(pos.xy), 0)":"1.0"};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${u?", effectValues":""});
  return mix(color, result, frame.timeWeight.y);
}
`})}),x=[this.postPipelines.input];o&&x.push(o);let d=this.device.createRenderPipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:x}),vertex:{module:y,entryPoint:"fullscreen"},fragment:{module:y,entryPoint:"run",targets:[{format:N}]}}).then((s)=>{this.pending.get(e)===d&&(this.pending.delete(e),this.compiled.set(e,{pipeline:s,layout:o,maps:p}))}).catch((s)=>{throw this.pending.get(e)===d&&this.pending.delete(e),s});return this.pending.set(e,d),d}};export{F as EffectGpu};
