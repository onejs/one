import { useMemo, type CSSProperties } from 'react'
import { aim, kelvin } from '../math'
import { create, type Init } from '../world'
import {
  Ambient,
  DirectionalLight,
  Exposure,
  meshStore,
  Model,
  PerspectiveCamera,
  Shadow,
  ShadowBounds,
  Sky,
  standard,
  Tonemap,
  Transform,
  Volume,
} from './components'
import { defaults, orbitControls } from './input'
import { View } from './react'
import type { FrameStats, Quality } from './quality'

export type ModelViewerPart = Init<typeof Transform.fields> &
  Pick<Init<typeof Model.fields>, 'material' | 'color'> & { mesh: number }

export type ModelViewerProps = {
  parts: readonly ModelViewerPart[]
  quality?: Quality
  style?: CSSProperties
  onFrame?: (stats: FrameStats) => void
}

const origin: [number, number, number] = [0, 0, 0]
const unit: [number, number, number] = [1, 1, 1]
const identity: [number, number, number, number] = [0, 0, 0, 1]
const fov = 0.75

export function ModelViewer({ parts, quality, style, onFrame }: ModelViewerProps) {
  const { world, camera } = useMemo(() => {
    const world = create()
    world.use(defaults())
    const points: number[] = []
    for (const part of parts) {
      const geometry = meshStore.get(part.mesh)
      if (!geometry) throw new Error(`Unknown One game mesh ${part.mesh}`)
      const position = part.position ?? origin
      const scale = part.scale ?? unit
      const [qx, qy, qz, qw] = part.rotation ?? identity
      for (let i = 0; i < geometry.vertices.length; i += 9) {
        const x = geometry.vertices[i] * scale[0]
        const y = geometry.vertices[i + 1] * scale[1]
        const z = geometry.vertices[i + 2] * scale[2]
        const tx = 2 * (qy * z - qz * y)
        const ty = 2 * (qz * x - qx * z)
        const tz = 2 * (qx * y - qy * x)
        points.push(
          x + qw * tx + (qy * tz - qz * ty) + position[0],
          y + qw * ty + (qz * tx - qx * tz) + position[1],
          z + qw * tz + (qx * ty - qy * tx) + position[2],
        )
      }
      world.spawn(
        Transform({ position, scale, rotation: part.rotation }),
        Model({
          mesh: part.mesh,
          material: part.material ?? standard,
          color: part.color,
        }),
      )
    }

    let target: [number, number, number] = [0, 0, 0]
    let radius = 1
    if (points.length) {
      const min = [Infinity, Infinity, Infinity]
      const max = [-Infinity, -Infinity, -Infinity]
      for (let i = 0; i < points.length; i++) {
        min[i % 3] = Math.min(min[i % 3], points[i])
        max[i % 3] = Math.max(max[i % 3], points[i])
      }
      target = [(min[0] + max[0]) / 2, (min[1] + max[1]) / 2, (min[2] + max[2]) / 2]
      radius = 0.1
      for (let i = 0; i < points.length; i += 3)
        radius = Math.max(
          radius,
          Math.hypot(
            points[i] - target[0],
            points[i + 1] - target[1],
            points[i + 2] - target[2],
          ),
        )
    }

    const fit = (radius / Math.sin(fov / 2)) * 1.15
    const camera = world.spawn(
      Transform(),
      PerspectiveCamera({ fov, near: 0.05, far: fit * 10 }),
    )
    world.use(
      orbitControls(camera, {
        target,
        radius: fit,
        radiusRange: [radius * 1.05, fit * 3],
      }),
    )

    world.spawn(
      Transform({ rotation: aim([-0.4, -1, -0.3]) }),
      DirectionalLight({ color: kelvin(5800), illuminance: 45_000, angularSize: 0.0093 }),
      Shadow({ size: 1024, update: 'moved' }),
      ShadowBounds({ center: target, radius: radius * 1.8 }),
    )
    world.spawn(
      Volume(),
      Sky(),
      Ambient({ intensity: 4000, hemisphere: true }),
      Exposure({ ev100: 11.5 }),
      Tonemap({ curve: 'aces' }),
    )

    return { world, camera }
  }, [parts])

  return (
    <View
      world={world}
      cameras={camera}
      quality={quality}
      present="on-demand"
      style={style}
      onFrame={onFrame}
    />
  )
}
