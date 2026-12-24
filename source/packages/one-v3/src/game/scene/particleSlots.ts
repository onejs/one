import * as d from 'typegpu/data'
import { bufferSlot } from './buffers'

/** one particle on the GPU; the kernel writes it and the draw reads it by instance index */
export const ParticleSlot = /* @__PURE__ */ d.struct({
  positionSize: d.vec4f,
  color: d.vec4f,
  velocity: d.vec3f,
  start: d.f32,
  last: d.f32,
  generation: d.u32,
  initialized: d.u32,
})

export const simulatedParticles = /* @__PURE__ */ bufferSlot(ParticleSlot, 'write')
export const drawnParticles = /* @__PURE__ */ bufferSlot(ParticleSlot)
