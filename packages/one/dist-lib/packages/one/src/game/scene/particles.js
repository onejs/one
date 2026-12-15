import S from"typegpu";import*as e from"typegpu/data";import{materialStore as x,mesh as F,ParticleBatch as m,standard as E}from"./components.js";import{place as M,plane as O}from"./geometry.js";var k={position:e.vec3f,velocity:e.vec3f,size:e.f32,color:e.vec4f},q={arrayStride:64,stepMode:"instance",attributes:[{shaderLocation:9,offset:0,format:"float32x4"},{shaderLocation:10,offset:16,format:"float32x4"}]},z=new WeakMap,T;function $(P,n,d,a,s,o,c,r,t){let i=S.resolve({externals:{Particle:P,spawnParticle:n,stepParticle:d},template:`
struct ParticleSlot {
  positionSize: vec4f,
  color: vec4f,
  velocity: vec3f,
  start: f32,
  last: f32,
  generation: u32,
  initialized: u32,
}

struct EmitterFrame {
  positionTime: vec4f,
  rotation: vec4f,
  scale: vec3f,
  seed: u32,
}

@group(0) @binding(0) var<storage, read_write> slots: array<ParticleSlot>;
@group(0) @binding(1) var<uniform> emitter: EmitterFrame;

fn rotateParticle(v: vec3f) -> vec3f {
  let q = emitter.rotation;
  let t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
}

@compute @workgroup_size(64)
fn simulate(@builtin(global_invocation_id) invocation: vec3u) {
  let index = invocation.x;
  let count = arrayLength(&slots);
  if (index >= count) { return; }
  var slot = slots[index];
  let time = emitter.positionTime.w;
  if (slot.initialized == 0u) {
    slot.start = time;
    slot.last = time;
    slot.initialized = 1u;
  }
  let elapsed = max(0.0, time - slot.start);
  let rate = f32(${s});
  let burst = ${o}u;
  let total = u32(min(elapsed * rate, f32(0xffffff00u - burst))) + burst;
  if (index >= total) {
    slots[index] = slot;
    return;
  }
  let generation = index + ((total - 1u - index) / count) * count + 1u;
  let age = max(0.0, elapsed - f32(generation - min(generation, burst)) / max(rate, 1e-20));
  let life = f32(${c});
  if (age >= life) {
    slot.positionSize.w = 0.0;
  } else {
    var particle: Particle;
    particle.position = slot.positionSize.xyz;
    particle.velocity = slot.velocity;
    particle.size = slot.positionSize.w;
    particle.color = slot.color;
    if (generation != slot.generation) {
      let seed = emitter.seed ^ (generation * 0x9e3779b9u);
      particle = spawnParticle(index, seed);
      ${r?`
      particle.position = emitter.positionTime.xyz + rotateParticle(particle.position * emitter.scale);
      particle.velocity = rotateParticle(particle.velocity * emitter.scale);
      particle.size *= max(abs(emitter.scale.x), max(abs(emitter.scale.y), abs(emitter.scale.z)));
      `:""}
      slot.generation = generation;
    }
    let dt = min(age, time - slot.last);
    if (dt > 0.0) { particle = stepParticle(particle, dt, age / life); }
    slot.positionSize = vec4f(particle.position, max(0.0, particle.size));
    slot.color = particle.color;
    slot.velocity = particle.velocity;
  }
  slot.last = time;
  slots[index] = slot;
}
`});return{source:a,compute:i,placement:`
  let size = max(in.particlePose.w, 1e-6);
  let center = in.particlePose.xyz;
  ${r||t?`
  var placed = place(${r?"vec3f(0.0)":"center"}, in.normal, instance);
  ${r?"placed.world = center;":""}
  ${t?`
  let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
  let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
  let facing = mat3x3f(right, up, cross(right, up));
  if (volumeOutput) { placed.localEye = transpose(facing) * (eyePosition() - placed.world) / size; }
  placed.world += facing * (in.position * size);
  placed.normal = facing * in.normal;
  `:`
  if (volumeOutput) { placed.localEye = (eyePosition() - center) / size; }
  placed.world += in.position * size;
  placed.normal = in.normal;
  `}
  return placed;
`:`
  var placed = place(center + in.position * size, in.normal, instance);
  if (volumeOutput) { placed.localEye = (placed.localEye - center) / size; }
  return placed;
`}
`,layout:q}}var N=Object.assign(function({mesh:n,material:d,maxCount:a,rate:s=20,burst:o=0,lifetime:c=1,space:r="local",spawn:t,step:i}){if(!Number.isInteger(a)||a<0||a>2**21)throw new RangeError("Scene.Particles maxCount must be between 0 and 2097152");if(!Number.isInteger(o)||o<0||o>a)throw new RangeError("Scene.Particles burst must fit maxCount");if(!Number.isFinite(Math.fround(s))||s<0||!Number.isFinite(Math.fround(c))||Math.fround(c)<=0||r!=="local"&&r!=="world")throw new RangeError("Scene.Particles requires a nonnegative rate, positive lifetime and local or world space");let l=t.shell.returnType;if(!e.isWgslStruct(l)||Object.keys(l.propTypes).length!==4||Object.entries(k).some(([y,b])=>l.propTypes[y]!==b)||t.shell.argTypes.length!==2||t.shell.argTypes[0]!==e.u32||t.shell.argTypes[1]!==e.u32||i.shell.argTypes.length!==3||i.shell.argTypes[0]!==l||i.shell.argTypes[1]!==e.f32||i.shell.argTypes[2]!==e.f32||i.shell.returnType!==l)throw new TypeError("Scene.Particles requires spawn(u32, u32) and step(Particle, f32, f32) returning Particle");let g=x.resolve(d||E);if(!g)throw new RangeError("Scene.Particles requires a material asset");let w=n===void 0,v=g.id,u=z.get(t);u||z.set(t,u=new WeakMap);let f=u.get(i);f||u.set(i,f=new Map);let h=[v,s,o,c,r,w].join("/"),p=f.get(h);if(!p||!x.get(p)){let y=$(l,t,i,v,s,o,c,r==="world",w);p=x.register({...g.value,instances:void 0,particles:y},{forEachDependency:b=>b(v)}),f.set(h,p)}return n===void 0&&(T??=F({...M(O({}),{rotation:[Math.PI/2,0,0]}),uv:new Float32Array([0,0,1,0,0,1,1,1])}),n=T),m({mesh:n,material:p,maxCount:a})},{kind:m.kind,id:m.id,fields:m.fields});export{N as Particles};
