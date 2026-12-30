import type { World } from '../world'
import type { NativeScene } from './nativeScene'

// order matches peach::world::PassKind in core-abi/world/renderer.h
const PASS_NAMES = [
  'world.cull',
  'world.clusters',
  'world.levels',
  'world.ocean',
  'world.particles',
  'world.compute',
  'world.probes',
  'world.env.mip',
  'world.occlusion.hide',
  'world.occlusion.capture',
  'world.shadow',
  'world.atlas',
  'world.reflect',
  'world.opaque',
  'world.survey',
  'world.liquid',
  'world.blended',
  'world.ao.half',
  'world.ao',
  'world.fog',
  'world.ao+fog',
  'world.effect.opaque',
  'world.restore',
  'world.ssr.capture',
  'world.ssr.mip',
  'world.motion',
  'world.motion.blur',
  'world.dof',
  'world.effect.hdr',
  'world.effect.display',
  'world.bloom.extract',
  'world.bloom.down',
  'world.bloom.up',
  'world.composite',
  'world.grade',
  'world.present',
  'world.mip',
  'world.display',
  'world.display.over',
  'world.taa.survey',
  'world.taa.resolve',
  'world.taa.present',
  'world.depth.resolve',
] as const

export type PassTiming = {
  readonly name: string
  readonly gpuMs: number | null
  readonly cpuMs: number
  readonly draws: number
}

const byWorld = new WeakMap<World, Set<NativeScene>>()
const worldOf = new WeakMap<NativeScene, World>()
const worldEnabled = new WeakSet<World>()
const sceneEnabled = new WeakMap<NativeScene, boolean>()
const allScenes = new Set<NativeScene>()
const unsupported = new WeakSet<NativeScene>()
let globalEnabled = false

function syncScene(scene: NativeScene) {
  if (unsupported.has(scene)) return
  const world = worldOf.get(scene)
  const want = globalEnabled || (world !== undefined && worldEnabled.has(world))
  if (sceneEnabled.get(scene) === want) return
  try {
    scene(16, want)
    sceneEnabled.set(scene, want)
  } catch {
    unsupported.add(scene)
  }
}

function decodeScene(scene: NativeScene): PassTiming[] {
  if (unsupported.has(scene)) return []
  let raw: Float32Array
  try {
    raw = scene(17)
  } catch {
    unsupported.add(scene)
    return []
  }
  const out: PassTiming[] = []
  for (let i = 0; i + 3 < raw.length; i += 4) {
    const kind = raw[i]! | 0
    const gpu = raw[i + 1]!
    out.push({
      name: PASS_NAMES[kind] ?? `world.pass.${kind}`,
      gpuMs: gpu >= 0 ? gpu : null,
      cpuMs: raw[i + 2]!,
      draws: raw[i + 3]!,
    })
  }
  return out
}

export function registerProfileScene(world: World, scene: NativeScene) {
  let set = byWorld.get(world)
  if (!set) byWorld.set(world, (set = new Set()))
  set.add(scene)
  worldOf.set(scene, world)
  allScenes.add(scene)
  sceneEnabled.set(scene, false)
  syncScene(scene)
  return () => {
    set?.delete(scene)
    worldOf.delete(scene)
    sceneEnabled.delete(scene)
    allScenes.delete(scene)
  }
}

export function setWorldProfiling(world: World, enabled: boolean) {
  if (enabled) worldEnabled.add(world)
  else worldEnabled.delete(world)
  const set = byWorld.get(world)
  if (!set) return
  for (const scene of set) syncScene(scene)
}

export function readWorldProfile(world: World): PassTiming[] {
  const set = byWorld.get(world)
  if (!set) return []
  const out: PassTiming[] = []
  for (const scene of set) out.push(...decodeScene(scene))
  return out
}

export function readAllProfiles(): PassTiming[] {
  const out: PassTiming[] = []
  for (const scene of allScenes) out.push(...decodeScene(scene))
  return out
}

// internal probe for dev tooling and device benchmarks; not part of the public one/game API
declare global {
  var __oneSceneProfile:
    | {
        enable(on: boolean): void
        read(): PassTiming[]
      }
    | undefined
}

if (typeof globalThis !== 'undefined' && !globalThis.__oneSceneProfile) {
  globalThis.__oneSceneProfile = {
    enable(on: boolean) {
      globalEnabled = Boolean(on)
      for (const scene of allScenes) syncScene(scene)
    },
    read: readAllProfiles,
  }
}
