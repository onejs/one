import { Skin, skeleton } from '../animation'
import { nodeTransform, open } from './glb'
import type { AnimationTrack, SkeletonNode } from '../animation/data'
import type { Geometry } from './components'

type Document = ReturnType<typeof open>
const interpolations = {
  LINEAR: 'linear',
  STEP: 'step',
  CUBICSPLINE: 'cubicSpline',
} satisfies Record<string, NonNullable<AnimationTrack['interpolation']>>

export function readGlbClip(data: ArrayBuffer, selector: number | string) {
  const { gltf, read } = open(data)
  const animation =
    typeof selector === 'number'
      ? gltf.animations?.[selector]
      : gltf.animations?.find(({ name }) => name === selector)
  if (!animation) throw new RangeError(`glTF animation ${selector} does not exist`)
  const tracks: AnimationTrack[] = []
  for (const { sampler, target } of animation.channels) {
    const { node, path } = target
    if (node === undefined || path === 'weights') continue
    const source = animation.samplers[sampler]
    const interpolation = interpolations[source.interpolation ?? 'LINEAR']
    const times = read(source.input)
    const values = read(source.output)
    if (
      !gltf.nodes[node] ||
      !interpolation ||
      times.width !== 1 ||
      times.componentType !== 5126 ||
      values.width !== (path === 'rotation' ? 4 : 3)
    )
      throw new Error('invalid glTF animation')
    tracks.push({ node, path, times: times.values, values: values.values, interpolation })
  }
  return tracks
}

export function glbSkins({ gltf, read }: Document, pool?: number) {
  const parents: number[] = []
  for (const [parent, node] of gltf.nodes.entries())
    for (const child of node.children ?? []) parents[child] = parent
  const nodes = gltf.nodes.map((node, index): SkeletonNode => {
    const { position, rotation, scale } = nodeTransform(node)
    return { parent: parents[index], translation: position, rotation, scale }
  })
  return (index: number) => {
    const skin = gltf.skins?.[index]
    if (!skin) throw new Error('invalid glTF skin index')
    let inverseBindMatrices: Float32Array | undefined
    if (skin.inverseBindMatrices !== undefined) {
      const matrices = read(skin.inverseBindMatrices)
      const size = skin.joints.length * 16
      if (
        matrices.width !== 16 ||
        matrices.componentType !== 5126 ||
        matrices.values.length < size
      )
        throw new Error('invalid glTF inverse bind matrices')
      inverseBindMatrices = matrices.values.subarray(0, size)
    }
    const id = skeleton({ nodes, joints: skin.joints, inverseBindMatrices }, { pool })
    return {
      id,
      bundle: Skin({ skeleton: id }),
      vertices(attributes: Record<string, number>): NonNullable<Geometry['skin']> {
        const joints = read(attributes.JOINTS_0)
        const weights = read(attributes.WEIGHTS_0)
        if (
          joints.width !== 4 ||
          weights.width !== 4 ||
          joints.values.length !== weights.values.length ||
          joints.normalized ||
          ![5121, 5123].includes(joints.componentType) ||
          !(
            weights.componentType === 5126 ||
            (weights.normalized && [5121, 5123].includes(weights.componentType))
          ) ||
          joints.values.some((joint) => joint >= skin.joints.length)
        )
          throw new Error('invalid glTF skin vertex attributes')
        return { joints: Uint16Array.from(joints.values), weights: weights.values }
      },
    }
  }
}
