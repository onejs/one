import*as e from"typegpu/data";import{ownAssets as T,touchAsset as S}from"../assets.js";import{buffer as E}from"./buffers.js";import{materialStore as h,mesh as F,ParticleEmitter as d,InstanceBatch as q,standard as O}from"./components.js";import{Compute as $,computeStore as k}from"./compute.js";import{place as A,plane as I}from"./geometry.js";import{ParticleSlot as M,simulatedParticles as N}from"./particleSlots.js";var R={position:e.vec3f,velocity:e.vec3f,size:e.f32,color:e.vec4f},w;function j(y,a,m,t,p,l,r,o){return{source:{body:`
fn rotateParticle(v: vec3f) -> vec3f {
  let q = frame.rotation;
  let t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
}

@compute @workgroup_size(64)
fn run(@builtin(global_invocation_id) invocation: vec3u) {
  let index = invocation.x;
  let count = arrayLength(&data0);
  if (index >= count) { return; }
  var slot = data0[index];
  let time = frame.timeDt.x;
  if (slot.initialized == 0u) {
    slot.start = time;
    slot.last = time;
    slot.initialized = 1u;
  }
  let elapsed = max(0.0, time - slot.start);
  let rate = f32(${t});
  let burst = ${p}u;
  let total = u32(min(elapsed * rate, f32(0xffffff00u - burst))) + burst;
  if (index >= total) {
    data0[index] = slot;
    return;
  }
  let generation = index + ((total - 1u - index) / count) * count + 1u;
  let age = max(0.0, elapsed - f32(generation - min(generation, burst)) / max(rate, 1e-20));
  let life = f32(${l});
  if (age >= life) {
    slot.positionSize.w = 0.0;
  } else {
    var particle: Particle;
    particle.position = slot.positionSize.xyz;
    particle.velocity = slot.velocity;
    particle.size = slot.positionSize.w;
    particle.color = slot.color;
    if (generation != slot.generation) {
      let seed = frame.count.w ^ (generation * 0x9e3779b9u);
      particle = spawnParticle(index, seed);
      ${r?`
      particle.position = frame.position.xyz + rotateParticle(particle.position * frame.scale.xyz);
      particle.velocity = rotateParticle(particle.velocity * frame.scale.xyz);
      particle.size *= max(abs(frame.scale.x), max(abs(frame.scale.y), abs(frame.scale.z)));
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
  data0[index] = slot;
}
`,externals:{Particle:y,spawnParticle:a,stepParticle:m}},placement:`
  let size = max(particle.positionSize.w, 1e-6);
  let center = particle.positionSize.xyz;
  ${r||o?`
  var placed = place(${r?"vec3f(0.0)":"center"}, in.normal, instance);
  ${r?"placed.world = center;":""}
  ${o?`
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
`}}var H=Object.assign(function({mesh:a,material:m,maxCount:t,rate:p=20,burst:l=0,lifetime:r=1,space:o="local",spawn:n,step:i}){if(!Number.isInteger(t)||t<0||t>2**21)throw new RangeError("Scene.Particles maxCount must be between 0 and 2097152");if(!Number.isInteger(l)||l<0||l>t)throw new RangeError("Scene.Particles burst must fit maxCount");if(!Number.isFinite(Math.fround(p))||p<0||!Number.isFinite(Math.fround(r))||Math.fround(r)<=0||o!=="local"&&o!=="world")throw new RangeError("Scene.Particles requires a nonnegative rate, positive lifetime and local or world space");let s=n.shell.returnType;if(!e.isWgslStruct(s)||Object.keys(s.propTypes).length!==4||Object.entries(R).some(([c,P])=>s.propTypes[c]!==P)||n.shell.argTypes.length!==2||n.shell.argTypes[0]!==e.u32||n.shell.argTypes[1]!==e.u32||i.shell.argTypes.length!==3||i.shell.argTypes[0]!==s||i.shell.argTypes[1]!==e.f32||i.shell.argTypes[2]!==e.f32||i.shell.returnType!==s)throw new TypeError("Scene.Particles requires spawn(u32, u32) and step(Particle, f32, f32) returning Particle");let u=h.resolve(m||O);if(!u)throw new RangeError("Scene.Particles requires a material asset");let v=d({maxCount:t});if(!t)return[v];let{source:x,placement:z}=j(s,n,i,p,l,r,o==="world",a===void 0),f=E(M,{count:t}),g=k.register({source:x,buffers:[{slot:N,buffer:f}]},{forEachDependency:c=>c(f)});S(g);let b=h.register({...u.value,instances:void 0,particles:{source:u.id,placement:z,buffer:f}},{forEachDependency(c){c(u.id),c(f)}});return T(u.record,b,g,f),a===void 0&&(w??=F({...A(I({}),{rotation:[Math.PI/2,0,0]}),uv:new Float32Array([0,0,1,0,0,1,1,1])}),a=w),[v,$({compute:g,count:[t,1,1]}),q({mesh:a,material:b,count:t})]},{kind:d.kind,id:d.id,fields:d.fields});export{H as Particles};
