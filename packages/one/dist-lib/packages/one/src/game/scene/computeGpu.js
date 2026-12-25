import _ from"typegpu";import{recordOf as $}from"../assets.js";import{gpuBuffer as L}from"./bufferGpu.js";import{countBuffers as U}from"./buffers.js";import{ViewCamera as D}from"./cameraInput.js";import{Compute as S,ComputeInput as T,computeStore as x}from"./compute.js";import{bufferMaps as E,mapLayoutEntries as V,textureMaps as z,textureShader as F}from"./materialTextures.js";import{opaqueFogWGSL as R}from"./opaqueFog.js";import{unrollLoops as N}from"./unrollLoops.js";var q=(P,r,n)=>`
struct scene_CameraFrame { view: ViewCamera, origin: vec4f, fogColorNear: vec4f, fog: vec4f }
@group(0) @binding(1) var<uniform> scene_camera: scene_CameraFrame;

fn scene_pixel(pixel: vec2u) -> vec2i {
  let camera = scene_camera;
  return vec2i(camera.origin.xy) + vec2i(min(pixel, vec2u(camera.view.size) - 1u));
}
${r?`@group(0) @binding(2) var scene_depth: texture_depth_${P?"multisampled_":""}2d;`:""}
${n?`
@group(0) @binding(3) var scene_color: texture_2d<f32>;
${R}
fn scene_opaqueLight(at: vec2i) -> vec4f {
  let camera = scene_camera;
  let mist = scene_mistAt(at, textureLoad(scene_depth, at, 0), vec4f(camera.origin.xy, camera.view.size),
    camera.view.inverseViewProjection, camera.view.eye, camera.fogColorNear, camera.fog, frame.timeDt.x);
  return scene_withoutFog(textureLoad(scene_color, at, 0), camera.fogColorNear.rgb, mist);
}`:""}
`,k=class{constructor(r,n,l,e){this.device=r;this.msaa=n;this.world=l;this.lights=e}compiled=new Map;pending=new Map;shared=new Map;frameLayout({camera:r,depth:n,color:l}){let e=GPUShaderStage.COMPUTE,t=[{binding:0,visibility:e,buffer:{}}];return r&&t.push({binding:1,visibility:e,buffer:{}}),n&&t.push({binding:2,visibility:e,texture:{sampleType:"depth",multisampled:this.msaa}}),l&&t.push({binding:3,visibility:e,texture:{}}),this.device.createBindGroupLayout({entries:t})}needsTextures(){return x.entries().some(({value:r})=>r&&"kernel"in r&&r.textures?.length)}assets(r,n,l){let e=[];for(let t of U){let o=L(this.device,t);o?e.push({id:t,buffer:o}):U.delete(t)}for(let{id:t}of x.entries()){let o=x.resolve(t);if(!o)continue;let i=this.compiled.get(o.id);if(!i){this.pending.has(o.id)||l(this.compile(o.id,o.value,t),t);continue}let p=[],f=[];for(let[d,s]of i.maps.entries()){let v=i.bindings[d];if(s.kind==="buffer"){let a=L(this.device,s.id);if(!a)break;p.push(a),f.push({binding:v,resource:{buffer:a}})}else{if(!r)break;let a=$(s.id)?.kind==="renderTarget";if(a&&!n(s.id))break;let{view:b,sampler:m}=r.get(s,a),w=n(s.id)??b;p.push(w),f.push({binding:v,resource:w}),s.slot?.access!=="write"&&f.push({binding:v+1,resource:m})}}if(p.length!==i.maps.length)continue;i.layout&&p.some((d,s)=>d!==i.resources[s])&&(i.resources=p,i.group=this.device.createBindGroup({layout:i.layout,entries:f}));let[y,h,g]="kernel"in o.value&&o.value.workgroup||[64,1,1];e.push({id:t,pipeline:i.pipeline,workgroup:[y,h,g],bindings:i.group,...i.reads})}return e}evict(r){this.compiled.delete(r),this.pending.delete(r)}async compile(r,n,l){let e="kernel"in n?n:void 0,t="source"in n?n.source:void 0,o=[...E(n.buffers,"Scene.compute"),...z(e?.textures,"Scene.compute")],{config:i,declarations:p,externals:f,bindings:y}=F(o,0),h=!!e?.reads?.sceneColor,g=h||!!e?.reads?.sceneDepth,d=e?.uniforms&&_.const(e.uniforms.schema,e.uniforms.schema(e.uniforms.value)),{lights:s,code:v}=this.lights.withLights(_.resolve({config:i,externals:{...f,...e?{ComputeInput:T,ViewCamera:D,userCompute:e.kernel}:t?.externals,...d&&{computeValues:d}},template:`
// count.w is the entity; position, rotation and scale are its own pose
struct ComputeFrame {
  count: vec4u, timeDt: vec4f, params: vec4f,
  position: vec4f, rotation: vec4f, scale: vec4f,
}
@group(0) @binding(0) var<uniform> frame: ComputeFrame;
${e?q(this.msaa,g,h):""}
${p}
${e?`
@compute @workgroup_size(${(e.workgroup??[64,1,1]).join(", ")})
fn run(@builtin(global_invocation_id) id: vec3u) {
  if (any(id >= frame.count.xyz)) { return; }
  userCompute(ComputeInput(id, frame.count.xyz, frame.timeDt.x, frame.timeDt.y, frame.params)${d?", computeValues":""});
}`:t?.body}
`})),a=N(v);for(let[u,c]of[["sceneDepth","loadSceneDepth"],["sceneColor","loadSceneColor"]])if(a.includes(c)&&!e?.reads?.[u])throw new Error(`Scene.${c} needs reads: { ${u}: true } on Scene.compute`);let b=g||s||a.includes("scene_camera.view");if(b)for(let u of this.world.query(S)){let c=u.get(S);if(c.compute===l&&c.stage==="frame")throw new Error("a kernel that reads its camera needs Scene.Compute stage: 'opaque'")}let m=this.shared.get(a);if(!m){let u={camera:b,depth:g,color:h,lights:s},c=V(o,y,()=>GPUShaderStage.COMPUTE),G=c.length?this.device.createBindGroupLayout({entries:c}):void 0,M=this.frameLayout(u);m={layout:G,reads:u,pipeline:this.device.createComputePipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:[M,...this.lights.groupsWithLights(this.device,G,s)]}),compute:{module:this.device.createShaderModule({code:a}),entryPoint:"run"}})},this.shared.set(a,m)}let{layout:w,reads:B}=m,C=m.pipeline.then(u=>{this.pending.get(r)===C&&(this.pending.delete(r),this.compiled.set(r,{pipeline:u,layout:w,reads:B,maps:o,bindings:y,resources:[]}))}).catch(u=>{throw this.pending.get(r)===C&&this.pending.delete(r),this.shared.delete(a),u});this.pending.set(r,C),await C}};export{k as ComputeGpu};
