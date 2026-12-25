import { recordOf } from '../assets'
import { Camera, materialStore, type Material } from './components'
import { renderTargetStore } from './renderTarget'
import type { World } from '../world'

/** what a camera with its own material draws a batch with, as Frame Core looks it up */
type CameraMaterial = { camera: number; target: number; place: number; material: number }

function edit(code: string, from: string, to: string) {
  if (!code.includes(from)) throw new Error(`the material shader has no ${from}`)
  return code.replace(from, to)
}

/** a data target takes the material's own values, where the scene's format needs them clamped */
const dataOutput = (code: string) =>
  edit(
    code,
    'let rgb = clamp(color.rgb, vec3f(0.0), vec3f(64512.0));',
    'let rgb = color.rgb;',
  )

const uintOutput = (code: string) => {
  const unlit = edit(
    dataOutput(code),
    '@fragment fn unlitMain(in: VertexOut) -> @location(0) vec4f',
    'fn unlitColor(in: VertexOut) -> vec4f',
  )
  const lit = edit(
    unlit,
    '@fragment fn litMain(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4f',
    'fn litColor(in: VertexOut, front: bool) -> vec4f',
  )
  return /* wgsl */ `${lit}
@fragment fn unlitMain(in: VertexOut) -> @location(0) vec4u { return vec4u(unlitColor(in)); }
@fragment fn litMain(in: VertexOut, @builtin(front_facing) front: bool) -> @location(0) vec4u {
  return vec4u(litColor(in, front));
}`
}

/** a target every camera draws with its own material holds exactly what those materials write */
export function dataTarget(world: World, target: number) {
  if (!renderTargetStore.get(target)?.format) return false
  let drawn = false
  for (const row of world.query(Camera)) {
    const camera = row.get(Camera)
    if (camera.target !== target) continue
    if (!camera.material) return false
    drawn = true
  }
  return drawn
}

/** batches that place their own instances need the camera's material compiled with that placement */
export class CameraMaterials {
  private readonly variants = new Map<string, number>()

  assets(world: World, ids: Set<number>) {
    const list: CameraMaterial[] = []
    const seen = new Set<string>()
    const placed = Array.from(ids).filter((id) => {
      const value = recordOf(id)?.kind === 'material' && materialStore.get(id)
      return value && (value.instances || value.particles) && !value.cameraMaterial
    })
    for (const row of world.query(Camera)) {
      const { material: camera, target: into } = row.get(Camera)
      if (!camera) continue
      const target = dataTarget(world, into) ? into : 0
      const format = target ? renderTargetStore.get(target)?.format : undefined
      for (const place of [0, ...placed]) {
        const key = `${camera}/${place}/${format ?? ''}`
        const use = `${key}/${target}`
        if (seen.has(use)) continue
        seen.add(use)
        const material =
          place || format ? this.variant(key, camera, place, format) : camera
        ids.add(material)
        list.push({ camera, target, place, material })
      }
    }
    return list
  }

  private variant(key: string, camera: number, place: number, format?: GPUTextureFormat) {
    const existing = this.variants.get(key)
    if (existing && materialStore.get(existing)) return existing
    const value = materialStore.get(camera)
    const placement = place ? materialStore.get(place) : undefined
    if (!value) return camera
    const variant: Material = {
      ...value,
      instances: placement?.instances,
      particles: placement?.particles,
      cameraMaterial: {
        source: camera,
        format,
        code: format && (format === 'r32uint' ? uintOutput : dataOutput),
      },
    }
    const id = materialStore.register(variant, {
      forEachDependency(visit) {
        visit(camera)
        if (place) visit(place)
      },
    })
    this.variants.set(key, id)
    return id
  }
}
