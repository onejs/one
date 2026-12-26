import G from"typegpu";import{recordOf as B}from"../assets.js";import{gpuBuffer as _}from"./bufferGpu.js";import{countBuffers as M}from"./buffers.js";import{ViewCamera as $}from"./cameraInput.js";import{Compute as L,ComputeInput as D,computeStore as U}from"./compute.js";import{bufferMaps as T,mapLayoutEntries as E,textureMaps as V,textureShader as z}from"./materialTextures.js";import{opaqueFogWGSL as F}from"./opaqueFog.js";import{unrollLoops as R}from"./unrollLoops.js";var N=(x,e,i)=>`
struct scene_CameraFrame { view: ViewCamera, origin: vec4f, fogColorNear: vec4f, fog: vec4f }
@group(0) @binding(1) var<uniform> scene_camera: scene_CameraFrame;

fn scene_pixel(pixel: vec2u) -> vec2i {
  let camera = scene_camera;
  return vec2i(camera.origin.xy) + vec2i(min(pixel, vec2u(camera.view.size) - 1u));
}
${e?`@group(0) @binding(2) var scene_depth: texture_depth_${x?"multisampled_":""}2d;`:""}
${i?`
@group(0) @binding(3) var scene_color: texture_2d<f32>;
${F}
fn scene_opaqueLight(at: vec2i) -> vec4f {
  let camera = scene_camera;
  let mist = scene_mistAt(at, textureLoad(scene_depth, at, 0), vec4f(camera.origin.xy, camera.view.size),
    camera.view.inverseViewProjection, camera.view.eye, camera.fogColorNear, camera.fog, frame.timeDt.x);
  return scene_withoutFog(textureLoad(scene_color, at, 0), camera.fogColorNear.rgb, mist);
}`:""}
`,S=class{constructor(e,i,r,n){this.device=e;this.msaa=i;this.world=r;this.lights=n}compiled=new Map;pending=new Map;shared=new Map;frameLayout({camera:e,depth:i,color:r}){let n=GPUShaderStage.COMPUTE,t=[{binding:0,visibility:n,buffer:{}}];return e&&t.push({binding:1,visibility:n,buffer:{}}),i&&t.push({binding:2,visibility:n,texture:{sampleType:"depth",multisampled:this.msaa}}),r&&t.push({binding:3,visibility:n,texture:{}}),this.device.createBindGroupLayout({entries:t})}needsTextures(){for(let[,e]of U.entries())if("kernel"in e&&e.textures?.length)return!0;return!1}assets(e,i,r){let n=[];for(let t of M){let p=_(this.device,t);p&&n.push({id:t,buffer:p})}for(let[t,p]of U.entries()){let o=this.compiled.get(t);if(!o){this.pending.has(t)||r(this.compile(t,p),t);continue}let m=[],l=[];for(let[f,a]of o.maps.entries()){let u=o.bindings[f];if(a.kind==="buffer"){let c=_(this.device,a.id);if(!c)break;m.push(c),l.push({binding:u,resource:{buffer:c}})}else{if(!e)break;let c=B(a.id)?.kind==="renderTarget";if(c&&!i(a.id))break;let{view:h,sampler:C}=e.get(a,c),b=i(a.id)??h;m.push(b),l.push({binding:u,resource:b}),a.slot?.access!=="write"&&l.push({binding:u+1,resource:C})}}if(m.length!==o.maps.length)continue;o.layout&&m.some((f,a)=>f!==o.resources[a])&&(o.resources=m,o.group=this.device.createBindGroup({layout:o.layout,entries:l}));let[g,v,y]="kernel"in p&&p.workgroup||[64,1,1];n.push({id:t,pipeline:o.pipeline,workgroup:[g,v,y],bindings:o.group,...o.reads})}return n}evict(e){this.compiled.delete(e),this.pending.delete(e)}async compile(e,i){let r="kernel"in i?i:void 0,n="source"in i?i.source:void 0,t=[...T(i.buffers,"Scene.compute"),...V(r?.textures,"Scene.compute")],{config:p,declarations:o,externals:m,bindings:l}=z(t,0),g=!!r?.reads?.sceneColor,v=g||!!r?.reads?.sceneDepth,y=r?.uniforms&&G.const(r.uniforms.schema,r.uniforms.schema(r.uniforms.value)),{lights:f,code:a}=this.lights.withLights(G.resolve({config:p,externals:{...m,...r?{ComputeInput:D,ViewCamera:$,userCompute:r.kernel}:n?.externals,...y&&{computeValues:y}},template:`
// count.w is the entity; position, rotation and scale are its own pose
struct ComputeFrame {
  count: vec4u, timeDt: vec4f, params: vec4f,
  position: vec4f, rotation: vec4f, scale: vec4f,
}
@group(0) @binding(0) var<uniform> frame: ComputeFrame;
${r?N(this.msaa,v,g):""}
${o}
${r?`
@compute @workgroup_size(${(r.workgroup??[64,1,1]).join(", ")})
fn run(@builtin(global_invocation_id) id: vec3u) {
  if (any(id >= frame.count.xyz)) { return; }
  userCompute(ComputeInput(id, frame.count.xyz, frame.timeDt.x, frame.timeDt.y, frame.params)${y?", computeValues":""});
}`:n?.body}
`})),u=R(a);for(let[s,d]of[["sceneDepth","loadSceneDepth"],["sceneColor","loadSceneColor"]])if(u.includes(d)&&!r?.reads?.[s])throw new Error(`Scene.${d} needs reads: { ${s}: true } on Scene.compute`);let c=v||f||u.includes("scene_camera.view");if(c)for(let s of this.world.query(L)){let d=s.get(L);if(d.compute===e&&d.stage==="frame")throw new Error("a kernel that reads its camera needs Scene.Compute stage: 'opaque'")}let h=this.shared.get(u);if(!h){let s={camera:c,depth:v,color:g,lights:f},d=E(t,l,()=>GPUShaderStage.COMPUTE),P=d.length?this.device.createBindGroupLayout({entries:d}):void 0,k=this.frameLayout(s);h={layout:P,reads:s,pipeline:this.device.createComputePipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:[k,...this.lights.groupsWithLights(this.device,P,f)]}),compute:{module:this.device.createShaderModule({code:u}),entryPoint:"run"}})},this.shared.set(u,h)}let{layout:C,reads:b}=h,w=h.pipeline.then(s=>{this.pending.get(e)===w&&(this.pending.delete(e),this.compiled.set(e,{pipeline:s,layout:C,reads:b,maps:t,bindings:l,resources:[]}))}).catch(s=>{throw this.pending.get(e)===w&&this.pending.delete(e),this.shared.delete(u),s});this.pending.set(e,w),await w}};export{S as ComputeGpu};
