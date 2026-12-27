import * as d from 'typegpu/data'
import { ownAssets, recordOf, touchAsset } from '../assets'
import { buffer } from './buffers'
import {
  materialStore,
  mesh as meshAsset,
  ParticleEmitter,
  InstanceBatch,
  standard,
} from './components'
import { Compute, computeStore } from './compute'
import { place, plane } from './geometry'
import { ParticleSlot, simulatedParticles } from './particleSlots'
import type { TgpuFn } from 'typegpu'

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
let quad: number | undefined

function program(
  schema: d.AnyWgslStruct,
  spawn: TgpuFn,
  step: TgpuFn,
  rate: number,
  burst: number,
  lifetime: number,
  world: boolean,
  billboard: boolean,
) {
  // frame is the compute entity's frame and data0 its one buffer, as ComputeGpu declares them
  const body = /* wgsl */ `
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
  let rate = f32(${rate});
  let burst = ${burst}u;
  let total = u32(min(elapsed * rate, f32(0xffffff00u - burst))) + burst;
  if (index >= total) {
    data0[index] = slot;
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
      let seed = frame.count.w ^ (generation * 0x9e3779b9u);
      particle = spawnParticle(index, seed);
      ${
        world
          ? `
      particle.position = frame.position.xyz + rotateParticle(particle.position * frame.scale.xyz);
      particle.velocity = rotateParticle(particle.velocity * frame.scale.xyz);
      particle.size *= max(abs(frame.scale.x), max(abs(frame.scale.y), abs(frame.scale.z)));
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
  data0[index] = slot;
}
`
  const placement = /* wgsl */ `
  let size = max(particle.positionSize.w, 1e-6);
  let center = particle.positionSize.xyz;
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
  return {
    source: {
      body,
      externals: { Particle: schema, spawnParticle: spawn, stepParticle: step },
    },
    placement,
  }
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
    const emitter = ParticleEmitter({ maxCount })
    if (!maxCount) return [emitter]
    const { source, placement } = program(
      schema,
      spawn,
      step,
      rate,
      burst,
      lifetime,
      space === 'world',
      mesh === undefined,
    )
    // each emitter owns its particles; kernels and pipelines with the same code are shared on the GPU
    const slots = buffer(ParticleSlot, { count: maxCount })
    const kernel = computeStore.register(
      { source, buffers: [{ slot: simulatedParticles, buffer: slots }] },
      { forEachDependency: (visit) => visit(slots) },
    )
    touchAsset(kernel)
    const variant = materialStore.register(
      {
        ...resolved.value,
        instances: undefined,
        particles: { source: resolved.id, placement, buffer: slots },
      },
      {
        forEachDependency(visit) {
          visit(resolved.id)
          visit(slots)
        },
      },
    )
    ownAssets(resolved.record, variant, kernel, slots)
    if (mesh === undefined) {
      if (!quad || !recordOf(quad)) {
        quad = meshAsset({
          ...place(plane({}), { rotation: [Math.PI / 2, 0, 0] }),
          uv: new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]),
        })
      }
      mesh = quad
    }
    return [
      emitter,
      Compute({ compute: kernel, count: [maxCount, 1, 1] }),
      InstanceBatch({ mesh, material: variant, count: maxCount }),
    ]
  },
  { kind: ParticleEmitter.kind, id: ParticleEmitter.id, fields: ParticleEmitter.fields },
)
