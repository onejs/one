import tgpu from 'typegpu'
import * as d from 'typegpu/data'
import { materialStore, mesh as meshAsset, ParticleBatch, standard } from './components'
import { place, plane } from './geometry'
import type { TgpuFn } from 'typegpu'

export type ParticleProgram = {
  source: number
  compute: string
  placement: string
  layout: GPUVertexBufferLayout
}

type ParticleOptions = {
  mesh?: number
  material: number
  maxCount: number
  rate?: number
  burst?: number
  lifetime?: number
  space?: 'local' | 'world'
  spawn: TgpuFn
  step: TgpuFn
}

const stateFields = { position: d.vec3f, velocity: d.vec3f, size: d.f32, color: d.vec4f }
const layout: GPUVertexBufferLayout = {
  arrayStride: 64,
  stepMode: 'instance',
  attributes: [
    { shaderLocation: 9, offset: 0, format: 'float32x4' },
    { shaderLocation: 10, offset: 16, format: 'float32x4' },
  ],
}
const variants = /* @__PURE__ */ new WeakMap<
  TgpuFn,
  WeakMap<TgpuFn, Map<string, number>>
>()
let quad: number | undefined

function program(
  schema: d.AnyWgslStruct,
  spawn: TgpuFn,
  step: TgpuFn,
  source: number,
  rate: number,
  burst: number,
  lifetime: number,
  world: boolean,
  billboard: boolean,
): ParticleProgram {
  const compute = tgpu.resolve({
    externals: { Particle: schema, spawnParticle: spawn, stepParticle: step },
    template: /* wgsl */ `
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
  let rate = f32(${rate});
  let burst = ${burst}u;
  let total = u32(min(elapsed * rate, f32(0xffffff00u - burst))) + burst;
  if (index >= total) {
    slots[index] = slot;
    return;
  }
  let generation = index + ((total - 1u - index) / count) * count + 1u;
  let age = max(0.0, elapsed - f32(generation - min(generation, burst)) / max(rate, 1e-20));
  let life = f32(${lifetime});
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
      ${
        world
          ? `
      particle.position = emitter.positionTime.xyz + rotateParticle(particle.position * emitter.scale);
      particle.velocity = rotateParticle(particle.velocity * emitter.scale);
      particle.size *= max(abs(emitter.scale.x), max(abs(emitter.scale.y), abs(emitter.scale.z)));
      `
          : ''
      }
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
`,
  })
  const placement = /* wgsl */ `
  let size = max(in.particlePose.w, 1e-6);
  let center = in.particlePose.xyz;
  ${
    world || billboard
      ? `
  var placed = place(${world ? 'vec3f(0.0)' : 'center'}, in.normal, instance);
  ${world ? 'placed.world = center;' : ''}
  ${
    billboard
      ? `
  let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
  let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
  let facing = mat3x3f(right, up, cross(right, up));
  if (volumeOutput) { placed.localEye = transpose(facing) * (eyePosition() - placed.world) / size; }
  placed.world += facing * (in.position * size);
  placed.normal = facing * in.normal;
  `
      : `
  if (volumeOutput) { placed.localEye = (eyePosition() - center) / size; }
  placed.world += in.position * size;
  placed.normal = in.normal;
  `
  }
  return placed;
`
      : `
  var placed = place(center + in.position * size, in.normal, instance);
  if (volumeOutput) { placed.localEye = (placed.localEye - center) / size; }
  return placed;
`
  }
`
  return { source, compute, placement, layout }
}

export const Particles = /* @__PURE__ */ Object.assign(
  function Particles({
    mesh,
    material,
    maxCount,
    rate = 20,
    burst = 0,
    lifetime = 1,
    space = 'local',
    spawn,
    step,
  }: ParticleOptions) {
    if (!Number.isInteger(maxCount) || maxCount < 0 || maxCount > 2 ** 21)
      throw new RangeError('Scene.Particles maxCount must be between 0 and 2097152')
    if (!Number.isInteger(burst) || burst < 0 || burst > maxCount)
      throw new RangeError('Scene.Particles burst must fit maxCount')
    if (
      !Number.isFinite(Math.fround(rate)) ||
      rate < 0 ||
      !Number.isFinite(Math.fround(lifetime)) ||
      Math.fround(lifetime) <= 0 ||
      (space !== 'local' && space !== 'world')
    )
      throw new RangeError(
        'Scene.Particles requires a nonnegative rate, positive lifetime and local or world space',
      )
    const schema = spawn.shell.returnType
    if (
      !d.isWgslStruct(schema) ||
      Object.keys(schema.propTypes).length !== 4 ||
      Object.entries(stateFields).some(([key, type]) => schema.propTypes[key] !== type) ||
      spawn.shell.argTypes.length !== 2 ||
      spawn.shell.argTypes[0] !== d.u32 ||
      spawn.shell.argTypes[1] !== d.u32 ||
      step.shell.argTypes.length !== 3 ||
      step.shell.argTypes[0] !== schema ||
      step.shell.argTypes[1] !== d.f32 ||
      step.shell.argTypes[2] !== d.f32 ||
      step.shell.returnType !== schema
    )
      throw new TypeError(
        'Scene.Particles requires spawn(u32, u32) and step(Particle, f32, f32) returning Particle',
      )

    const resolved = materialStore.resolve(material || standard)
    if (!resolved) throw new RangeError('Scene.Particles requires a material asset')
    const billboard = mesh === undefined
    const source = resolved.id
    let byStep = variants.get(spawn)
    if (!byStep) variants.set(spawn, (byStep = new WeakMap()))
    let byOptions = byStep.get(step)
    if (!byOptions) byStep.set(step, (byOptions = new Map()))
    const key = [source, rate, burst, lifetime, space, billboard].join('/')
    let variant = byOptions.get(key)
    if (!variant || !materialStore.get(variant)) {
      const particles = program(
        schema,
        spawn,
        step,
        source,
        rate,
        burst,
        lifetime,
        space === 'world',
        billboard,
      )
      variant = materialStore.register(
        { ...resolved.value, instances: undefined, particles },
        { forEachDependency: (visit) => visit(source) },
      )
      byOptions.set(key, variant)
    }
    if (mesh === undefined) {
      quad ??= meshAsset({
        ...place(plane({}), { rotation: [Math.PI / 2, 0, 0] }),
        uv: new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]),
      })
      mesh = quad
    }
    return ParticleBatch({ mesh, material: variant, maxCount })
  },
  { kind: ParticleBatch.kind, id: ParticleBatch.id, fields: ParticleBatch.fields },
)
