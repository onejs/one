import u from"typegpu";import{mapLayoutEntries as l}from"./materialTextures.js";var n=class{constructor(t){this.device=t;let e=GPUShaderStage.COMPUTE;this.input=t.createBindGroupLayout({entries:[{binding:0,visibility:e,buffer:{}},{binding:1,visibility:e,buffer:{type:"storage"}},{binding:2,visibility:e,buffer:{type:"storage"}}]})}compiled=new Map;pending=new Set;input;get(t,e,s){let i=u.resolve({names:"random",config:e?.config,externals:{...e?.externals,instancePlacement:t},template:`
struct LevelFrame {
  // the camera, and the share of its view a radius of 1 covers at a distance of 1, as in the culling pass
  measure: vec4f,
  count: u32,
  levels: u32,
  radius: f32,
  unused: u32,
  below: array<vec4u, 2>,
}
struct LevelDraw { indices: u32, instances: atomic<u32>, firstIndex: u32, baseVertex: i32, firstInstance: u32 }
@group(0) @binding(0) var<uniform> frame: LevelFrame;
@group(0) @binding(1) var<storage, read_write> slots: array<u32>;
@group(0) @binding(2) var<storage, read_write> draws: array<LevelDraw>;
${e?.declarations??""}
@compute @workgroup_size(64) fn pick(@builtin(global_invocation_id) id: vec3u) {
  let instance = id.x + id.y * 4194240u;
  if (instance >= frame.count) { return; }
  let m = instancePlacement(instance);
  let scale = sqrt(max(dot(m[0].xyz, m[0].xyz), max(dot(m[1].xyz, m[1].xyz), dot(m[2].xyz, m[2].xyz))));
  if (scale <= 0.0) { return; }
  let reach = select(distance(m[3].xyz, frame.measure.xyz), -1.0, frame.measure.w < 0.0);
  let size = u32(clamp(frame.radius * scale * frame.measure.w / reach, 0.0, 1.0) * 4095.0);
  var level = 0u;
  while (level + 1u < frame.levels && size < frame.below[level / 4u][level % 4u]) { level += 1u; }
  slots[level * frame.count + atomicAdd(&draws[level].instances, 1u)] = instance;
}
`}),r=this.compiled.get(i);if(r||this.pending.has(i))return r;this.pending.add(i);let a=e&&this.device.createBindGroupLayout({entries:l(e.maps,e.bindings,()=>GPUShaderStage.COMPUTE)});s(this.device.createComputePipelineAsync({layout:this.device.createPipelineLayout({bindGroupLayouts:a?[this.input,a]:[this.input]}),compute:{module:this.device.createShaderModule({code:i}),entryPoint:"pick"}}).then(o=>{this.compiled.set(i,{pipeline:o,input:this.input,maps:a})}).finally(()=>this.pending.delete(i)))}};export{n as InstanceLevels};
