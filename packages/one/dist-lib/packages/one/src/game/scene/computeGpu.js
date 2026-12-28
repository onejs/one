import G from"typegpu";import{recordOf as B}from"../assets.js";import{gpuBuffer as S}from"./bufferGpu.js";import{ViewCamera as M}from"./cameraInput.js";import{Compute as _,ComputeInput as $,computeStore as L}from"./compute.js";import{bufferMaps as D,mapLayoutEntries as T,textureMaps as R,textureShader as E}from"./materialTextures.js";import{opaqueFogWGSL as V}from"./opaqueFog.js";import{unrollLoops as z}from"./unrollLoops.js";var F=(x,t,o)=>`
struct scene_CameraFrame { view: ViewCamera, origin: vec4f, fogColorNear: vec4f, fog: vec4f }
@group(0) @binding(1) var<uniform> scene_camera: scene_CameraFrame;

fn scene_pixel(pixel: vec2u) -> vec2i {
  let camera = scene_camera;
  return vec2i(camera.origin.xy) + vec2i(min(pixel, vec2u(camera.view.size) - 1u));
}
${t?`@group(0) @binding(2) var scene_depth: texture_depth_${x?"multisampled_":""}2d;`:""}
${o?`
@group(0) @binding(3) var scene_color: texture_2d<f32>;
${V}
fn scene_opaqueLight(at: vec2i) -> vec4f {
  let camera = scene_camera;
  let mist = scene_mistAt(at, textureLoad(scene_depth, at, 0), vec4f(camera.origin.xy, camera.view.size),
    camera.view.inverseViewProjection, camera.view.eye, camera.fogColorNear, camera.fog, frame.timeDt.x);
  return scene_withoutFog(textureLoad(scene_color, at, 0), camera.fogColorNear.rgb, mist);
}`:""}
`,U=class{constructor(t,o,e,a){this.device=t;this.msaa=o;this.world=e;this.lights=a}compiled=new Map;pending=new Map;shared=new Map;frameLayout({camera:t,depth:o,color:e}){let a=GPUShaderStage.COMPUTE,c=[{binding:0,visibility:a,buffer:{}}];return t&&c.push({binding:1,visibility:a,buffer:{}}),o&&c.push({binding:2,visibility:a,texture:{sampleType:"depth",multisampled:this.msaa}}),e&&c.push({binding:3,visibility:a,texture:{}}),this.device.createBindGroupLayout({entries:c})}needsTextures(t){for(let o of t){let e=L.get(o);if(e&&"kernel"in e&&e.textures?.length)return!0}return!1}assets(t,o,e,a,c){let v=[];for(let s of o){let d=S(this.device,s);d&&v.push({id:s,buffer:d})}for(let s of t){let d=L.get(s);if(!d)continue;let r=this.compiled.get(s);if(!r){this.pending.has(s)||c(this.compile(s,d),s);continue}let m=[],f=[];for(let[p,i]of r.maps.entries()){let l=r.bindings[p];if(i.kind==="buffer"){let h=S(this.device,i.id);if(!h)break;m.push(h),f.push({binding:l,resource:{buffer:h}})}else{if(!e)break;let h=B(i.id),w=h?.kind==="renderTarget";if(w&&!a(i.id))break;let{view:g,sampler:n}=e.get(i,w);if(i.slot?.access==="write"&&h?.state!=="ready")break;let u=a(i.id)??g;m.push(u),f.push({binding:l,resource:u}),i.slot?.access!=="write"&&f.push({binding:l+1,resource:n})}}if(m.length!==r.maps.length)continue;r.layout&&m.some((p,i)=>p!==r.resources[i])&&(r.resources=m,r.group=this.device.createBindGroup({layout:r.layout,entries:f}));let[y,b,C]="kernel"in d&&d.workgroup||[64,1,1];v.push({id:s,pipeline:r.pipeline,workgroup:[y,b,C],bindings:r.group,...r.reads})}return v}evict(t){this.compiled.delete(t),this.pending.delete(t)}async compile(t,o){let e="kernel"in o?o:void 0,a="source"in o?o.source:void 0,c=[...D(o.buffers,"Scene.compute"),...R(e?.textures,"Scene.compute")],{config:v,declarations:s,externals:d,bindings:r}=E(c,0),m=!!e?.reads?.sceneColor,f=m||!!e?.reads?.sceneDepth,y=e?.uniforms&&G.const(e.uniforms.schema,e.uniforms.schema(e.uniforms.value)),{lights:b,code:C}=this.lights.withLights(G.resolve({names:"random",config:v,externals:{...d,...e?{ComputeInput:$,ViewCamera:M,userCompute:e.kernel}:a?.externals,...y&&{computeValues:y}},template:`
// count.w is the entity; position, rotation and scale are its own pose
struct ComputeFrame {
  count: vec4u, timeDt: vec4f, params: vec4f,
  position: vec4f, rotation: vec4f, scale: vec4f,
}
@group(0) @binding(0) var<uniform> frame: ComputeFrame;
${e?F(this.msaa,f,m):""}
${s}
${e?`
@compute @workgroup_size(${(e.workgroup??[64,1,1]).join(", ")})
fn run(@builtin(global_invocation_id) id: vec3u) {
  if (any(id >= frame.count.xyz)) { return; }
  userCompute(ComputeInput(id, frame.count.xyz, frame.timeDt.x, frame.timeDt.y, frame.params)${y?", computeValues":""});
}`:a?.body}
`})),p=z(C);for(let[n,u]of[["sceneDepth","loadSceneDepth"],["sceneColor","loadSceneColor"]])if(p.includes(u)&&!e?.reads?.[n])throw new Error(`Scene.${u} needs reads: { ${n}: true } on Scene.compute`);let i=f||b||p.includes("scene_camera.view");if(i)for(let n of this.world.query(_)){let u=n.get(_);if(u.compute===t&&u.stage==="frame")throw new Error("a kernel that reads its camera needs Scene.Compute stage: 'opaque'")}let l=this.shared.get(p);if(!l){let n={camera:i,depth:f,color:m,lights:b},u=T(c,r,()=>GPUShaderStage.COMPUTE),P=u.length?this.device.createBindGroupLayout({entries:u}):void 0,k=this.frameLayout(n);l={layout:P,reads:n,pipeline:this.device.createComputePipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:[k,...this.lights.groupsWithLights(this.device,P,b)]}),compute:{module:this.device.createShaderModule({code:p}),entryPoint:"run"}})},this.shared.set(p,l)}let{layout:h,reads:w}=l,g=l.pipeline.then(n=>{this.pending.get(t)===g&&(this.pending.delete(t),this.compiled.set(t,{pipeline:n,layout:h,reads:w,maps:c,bindings:r,resources:[]}))}).catch(n=>{throw this.pending.get(t)===g&&this.pending.delete(t),this.shared.delete(p),n});this.pending.set(t,g),await g}};export{U as ComputeGpu};
