import S from"typegpu";import{EffectInput as M}from"./effectInput.js";import{effectStore as y}from"./effects.js";import{bufferMaps as E,mapLayoutEntries as R,readOnly as _,textureShader as $}from"./materialTextures.js";import{opaqueFogWGSL as z}from"./opaqueFog.js";import{cachedPostPipeline as O}from"./post.js";import{unrollLoops as L}from"./unrollLoops.js";var x=`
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
`,w=(g,e=!1)=>`
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_${g?"multisampled_":""}2d;
struct EffectFrame {
  params: vec4f, region: vec4f, timeWeight: vec4f,
  eye: vec4f, right: vec4f, up: vec4f, forward: vec4f,
  ${e?"inverseViewProjection: mat4x4f, fogColorNear: vec4f, fog: vec4f,":""}
}
@group(0) @binding(2) var<uniform> frame: EffectFrame;
${e?`
${z}
fn scene_mistOver(at: vec2i) -> f32 {
  return scene_mistAt(at, textureLoad(depth, at, 0), frame.region, frame.inverseViewProjection, frame.eye.xyz,
    frame.fogColorNear, frame.fog, frame.timeWeight.x);
}
fn scene_sourceAt(at: vec2i) -> vec4f {
  return scene_withoutFog(textureLoad(source, at, 0), frame.fogColorNear.rgb, scene_mistOver(at));
}`:"fn scene_sourceAt(at: vec2i) -> vec4f { return textureLoad(source, at, 0); }"}

@vertex fn fullscreen(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
`,F=class g{constructor(e,t,r,a,n){this.device=e;this.msaa=t;this.sceneFormat=r;this.sceneLights=a;this.postPipelines=n}compiled=new Map;pending=new Map;postPipelines;static async create(e,t,r,a,n){let o=e.createBindGroupLayout({entries:[{binding:0,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"float"}},{binding:1,visibility:GPUShaderStage.FRAGMENT,texture:{sampleType:"depth",multisampled:a}},{binding:2,visibility:GPUShaderStage.FRAGMENT,buffer:{type:"uniform",hasDynamicOffset:!0}}]}),i=t.sceneFormat,[s,u,p]=await Promise.all([t.createPipelineAsync(r,"presentDisplay",x,!0),t.createPipelineAsync(i,"gradeDisplay",x),r==="rgba8unorm"?void 0:t.createPipelineAsync("rgba8unorm","presentDisplay",x,!0)]);return new g(e,a,i,n,{input:o,grade:u,canvas:s,ldr:p??s})}prepare(e){return Promise.all(Array.from(e,t=>{let r=y.resolve(t);if(!(!r||this.compiled.has(r.id)))return this.compileAsync(r.id,r.value)}))}needsTextures(e){for(let t of e){let r=y.resolve(t)?.value;if(r?.textures?.length||r?.buffers?.length)return!0}return!1}assets(e,t,r,a){let n=[];for(let o of e){let i=y.resolve(o);if(!i)continue;let s=this.compiled.get(i.id);if(!s){this.pending.has(i.id)||a(this.compileAsync(i.id,i.value),o);continue}let{pipeline:u,layout:p,lights:l,maps:f}=s;if(f.length&&!t)continue;let m=t&&f.map(h=>t.bind(h,r));m?.includes(void 0)||n.push({id:o,pipeline:u,layout:p,lights:l,display:i.value.stage==="display",opaque:i.value.stage==="opaque",depth:i.value.stage==="opaque"||!!i.value.reads?.sceneDepth,maps:m??[]})}return n}evict(e){this.compiled.delete(e),this.pending.delete(e)}async loadDepthOfField(){let{depthOfFieldWGSL:e}=await import("./depthOfFieldGpu.js");this.postPipelines.depthOfField=await this.postPipeline("depthOfField",e)}postPipeline(e,t,r=[],a){return this.pipeline(e,L(w(this.msaa)+t),r,this.device,a)}pipeline(e,t,r,a,n=[this.sceneFormat]){let o=`${this.sceneFormat}/${e}/${t}`;return O(this.device,o,()=>{let i=this.device.createShaderModule({code:t});return{layout:this.device.createPipelineLayout({bindGroupLayouts:[this.postPipelines.input,...r]}),vertex:{module:i,entryPoint:"fullscreen"},fragment:{module:i,entryPoint:e,targets:n.map(s=>({format:s}))}}},a)}compileAsync(e,t){let r=this.pending.get(e);if(r)return r;let{fragment:a,uniforms:n,textures:o,buffers:i,reads:s,stage:u}=t,p=u==="opaque",l=[...(o??[]).map(({slot:c,texture:D})=>({id:D,kind:c.kind,srgb:!1,slot:c})),...E(i,"Scene.effect")];_(l,"Scene.effect");let{config:f,declarations:m,externals:h,bindings:U}=$(l,0),v=n&&S.const(n.schema,n.schema(n.value)),P=R(l,U,()=>GPUShaderStage.FRAGMENT),b=P.length?this.device.createBindGroupLayout({entries:P}):void 0,{lights:G,code:A}=this.sceneLights.withLights(S.resolve({names:"random",config:f,externals:{...h,EffectInput:M,userEffect:a,...v&&{effectValues:v}},template:`
${w(this.msaa,p)}
${m}

@fragment fn run(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let drawn = textureLoad(source, vec2i(pos.xy), 0);
  let uv = (pos.xy - frame.region.xy) / frame.region.zw;
  if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { return drawn; }
  let color = scene_sourceAt(vec2i(pos.xy));
  let z = ${s?.sceneDepth?"textureLoad(depth, vec2i(pos.xy), 0)":"1.0"};
  let clip = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let ray = normalize(frame.forward.xyz + frame.right.xyz * (clip.x + frame.right.w) + frame.up.xyz * (clip.y + frame.up.w));
  let input = EffectInput(color, uv, 1.0 / frame.region.zw, z, frame.params, frame.timeWeight.x, frame.eye.xyz, ray);
  let result = userEffect(input${v?", effectValues":""});
  ${p?`// only what the effect changed is fogged again, so one that changes nothing leaves the pixel exact
  let changed = (result - color) * frame.timeWeight.y * vec4f(vec3f(1.0 - scene_mistOver(vec2i(pos.xy))), 1.0);
  return max(vec4f(0.0), drawn + changed);`:"return mix(color, result, frame.timeWeight.y);"}
}
`})),T=this.sceneLights.groupsWithLights(this.device,b,G),d=this.pipeline("run",L(A),T,t).then(c=>{this.pending.get(e)===d&&(this.pending.delete(e),this.compiled.set(e,{pipeline:c,layout:b,lights:G,maps:l}))}).catch(c=>{throw this.pending.get(e)===d&&this.pending.delete(e),c});return this.pending.set(e,d),d}};export{F as EffectGpu};
