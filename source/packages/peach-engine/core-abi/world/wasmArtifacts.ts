const worldWasmFiles = {
  worldWasm: 'world.wasm',
  worldAnimationWasm: 'world-animation.wasm',
  worldEffectsWasm: 'world-effects.wasm',
  worldParticlesWasm: 'world-particles.wasm',
  worldEnvironmentWasm: 'world-environment.wasm',
  worldLightingWasm: 'world-lighting.wasm',
} as const

export const worldWasmArtifacts = [
  ['world', 'worldWasm', worldWasmFiles.worldWasm],
  ['worldAnimation', 'worldAnimationWasm', worldWasmFiles.worldAnimationWasm],
  ['worldEffects', 'worldEffectsWasm', worldWasmFiles.worldEffectsWasm],
  ['worldParticles', 'worldParticlesWasm', worldWasmFiles.worldParticlesWasm],
  ['worldEnvironment', 'worldEnvironmentWasm', worldWasmFiles.worldEnvironmentWasm],
  ['worldLighting', 'worldLightingWasm', worldWasmFiles.worldLightingWasm],
] as const

export type WorldWasmResource = (typeof worldWasmArtifacts)[number][0]
export type WorldWasmField = (typeof worldWasmArtifacts)[number][1]

export function canvasKitWorldWasm(backend: string, file: string) {
  return `canvaskit-${backend}-${file}`
}

export function canvasKitWorldDelivery(backend: string): Record<WorldWasmField, string> {
  return {
    worldWasm: canvasKitWorldWasm(backend, worldWasmFiles.worldWasm),
    worldAnimationWasm: canvasKitWorldWasm(backend, worldWasmFiles.worldAnimationWasm),
    worldEffectsWasm: canvasKitWorldWasm(backend, worldWasmFiles.worldEffectsWasm),
    worldParticlesWasm: canvasKitWorldWasm(backend, worldWasmFiles.worldParticlesWasm),
    worldEnvironmentWasm: canvasKitWorldWasm(
      backend,
      worldWasmFiles.worldEnvironmentWasm,
    ),
    worldLightingWasm: canvasKitWorldWasm(backend, worldWasmFiles.worldLightingWasm),
  }
}
