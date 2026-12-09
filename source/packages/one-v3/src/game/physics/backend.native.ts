import type { CreatePhysics, PhysicsDriver } from './physicsContract'

declare global {
  var __peachCreatePhysics:
    | ((gravity: Float32Array, components: Uint32Array) => PhysicsDriver)
    | undefined
}

export const createPhysics: CreatePhysics = (gravity, components) => {
  const create = globalThis.__peachCreatePhysics
  if (!create) throw new Error('one/game/physics needs a One iOS host with physics')
  return create(gravity, components)
}
